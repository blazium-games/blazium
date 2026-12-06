"""After SCons. Windows and Linux, for a .NET (mono) editor profile: generate the C# glue with the editor this build
made, then build the GodotSharp assemblies into bin/GodotSharp, so they are part of the build's artifact; where the
builder cannot run that editor (Windows arm64; Linux x86_32, arm64 and arm32), build an x86_64 .NET editor with the
build's own scons command to generate the glue with, and remove its files from bin/ after. macOS: build the
other architectures (and, for templates, the debug target) with the build's own scons command, join each pair with
lipo into a universal binary, do the .NET steps for a .NET editor, and move them into the .app the CI packs in bin/,
so the .app (zipped by pre_archive.py) is the build's one deliverable, as in the CI. Android: build the other three
ABIs (and, for templates, the debug target) with the build's own scons command, then pack them with Gradle: the
templates' APKs, AARs and android_source.zip in bin/, or the editor's APKs for Android, Meta Quest and Pico, one
folder of bin/ each, signed with your keystore when those secrets are set. iOS: build the device's debug target and
the x86_64 simulator's two targets with the build's own scons command, put the four libraries and MoltenVK into a
copy of the Xcode export template and zip it into bin/, the build's one deliverable, as in the CI. Web: nothing;
SCons itself packs the editor or export template zip into bin/, as in the CI.

Replaces the CI's glue download (made by mono_glue_build.yml on Linux), its `Building C# Assemblies` step, and on
macOS its second-architecture compilations, `Prepare Editor`/`Prepare Templates` and the packing half of `Package
Editor`/`Package Templates`, on Android its other `Compilation` steps, `Decode the keystore` and the `gradlew`
steps, and on iOS its other `Compilation` steps, `Setup Template` and the zip of `Create Template`. The glue is
generated here from this commit's own editor, so it always matches the engine it is built for. A .NET template build
needs neither: the assemblies come with the editor."""

from __future__ import annotations

import base64
import json
import os
import pathlib
import platform
import shutil
import subprocess
import sys
import zipfile

import blazium_ci

GLUE_DIR = pathlib.Path("modules/mono/glue")
# The folders --generate-mono-glue writes; cleared first so a kept workspace never builds an earlier commit's files.
GENERATED_DIRS = (GLUE_DIR / "GodotSharp/GodotSharp/Generated", GLUE_DIR / "GodotSharp/GodotSharpEditor/Generated")
BUILD_ASSEMBLIES = pathlib.Path("modules/mono/build_scripts/build_assemblies.py")
MACOS_ARCHES = ("arm64", "x86_64")
MACOS_TEMPLATE_TARGETS = ("template_release", "template_debug")
# The CI's Android ABIs, the profile's own (arm64) first.
ANDROID_ARCHES = ("arm64", "arm32", "x86_64", "x86_32")
ANDROID_TEMPLATE_TARGETS = ("template_release", "template_debug")
ANDROID_JAVA = pathlib.Path("platform/android/java")
# Where Gradle puts the editor APKs; post_build moves each set into its artifact's folder.
ANDROID_EDITOR_BUILDS = pathlib.Path("bin/android_editor_builds")
# The Gradle task that packs each of the Android editor's artifacts, by variant ("" is the plain Android one).
ANDROID_EDITOR_TASKS = {
    "": "generateGodotEditor",
    "meta": "generateGodotHorizonOSEditor",
    "pico": "generateGodotPicoOSEditor",
}
# The CI's iOS libraries after the profile's own (template_release for the device): (target, arch, simulator), each
# with the template's xcframework and slice it goes in.
IOS_LIBRARIES = {
    ("template_release", "arm64", False): "libgodot.ios.release.xcframework/ios-arm64",
    ("template_debug", "arm64", False): "libgodot.ios.debug.xcframework/ios-arm64",
    ("template_release", "x86_64", True): "libgodot.ios.release.xcframework/ios-arm64_x86_64-simulator",
    ("template_debug", "x86_64", True): "libgodot.ios.debug.xcframework/ios-arm64_x86_64-simulator",
}
IOS_TEMPLATE = pathlib.Path("misc/dist/ios_xcode")
# The MoltenVK.xcframework slices the iOS export template leaves out, as the CI's `rm -rf .../{macos,tvos}*`.
IOS_MOLTENVK_DROPPED_SLICES = ("macos", "tvos")
ANDROID_SIGNING_KEYS = (
    "GODOT_ANDROID_SIGN_KEYSTORE_BAS64",
    "GODOT_ANDROID_KEYSTORE_ALIAS",
    "GODOT_ANDROID_SIGN_PASSWORD",
)


def only_one(in_repo: pathlib.Path, in_pattern: str, in_hint: str) -> pathlib.Path:
    """The single file of bin/ matching the pattern; anything else fails the build."""
    found = sorted((in_repo / "bin").glob(in_pattern))
    if len(found) != 1:
        raise SystemExit(
            f"Expected one bin/{in_pattern} from this build, found {[path.name for path in found] or 'none'}. {in_hint}"
        )
    return found[0]


def build_dotnet(in_repo: pathlib.Path, in_editor: pathlib.Path, in_platform: str) -> None:
    """Generate the C# glue with the built editor and build the GodotSharp assemblies into bin/GodotSharp."""
    for generated in GENERATED_DIRS:
        if (in_repo / generated).exists():
            shutil.rmtree(in_repo / generated)
    print(f"Generating the C# glue with {in_editor.name}")
    subprocess.run(
        [str(in_editor), "--headless", "--generate-mono-glue", str(in_repo / GLUE_DIR)], cwd=in_repo, check=True
    )
    missing = [str(generated) for generated in GENERATED_DIRS if not (in_repo / generated).is_dir()]
    if missing:
        raise SystemExit(
            f"{in_editor.name} --generate-mono-glue exited 0 but did not write {', '.join(missing)}. "
            "Run it by hand in the build's workspace to see why."
        )
    print("Building the GodotSharp assemblies into bin/GodotSharp")
    subprocess.run(
        [
            sys.executable,
            str(BUILD_ASSEMBLIES),
            f"--godot-output-dir={in_repo / 'bin'}",
            f"--godot-platform={in_platform}",
        ],
        cwd=in_repo,
        check=True,
    )


def windows_or_linux(in_repo: pathlib.Path, in_name: str, in_entry: blazium_ci.Profile) -> None:
    if not in_entry.mono or in_entry.template:
        print(f"{in_name}: no C# glue or assemblies to build (only a .NET editor build has them).")
        return
    hint = "Check that the profile's args hold target=editor and module_mono_enabled=yes."
    godot_platform, suffix = ("windows", ".mono.console.exe") if in_entry.os == "windows" else ("linuxbsd", ".mono")
    if not blazium_ci.builds_glue_editor(in_name):
        build_dotnet(
            in_repo, only_one(in_repo, f"*.{godot_platform}.editor.{in_entry.arch}{suffix}", hint), godot_platform
        )
        return
    bin_dir = in_repo / "bin"
    own = set(bin_dir.iterdir())
    settings = {"arch": "x86_64"}
    if in_entry.os == "windows":
        # MSVC, as the win-x64 profiles build, with the MSVC ANGLE of the glue editor's profile; no D3D12, whose
        # DLLs the x86_64 build would copy over the profile's own in bin/. The glue does not depend on the renderer.
        settings.update(use_mingw="no", use_llvm="no", d3d12="no")
    scons_again(in_repo, settings, [f"profile={blazium_ci.glue_editor_profile()}"])
    glue_editor_files = sorted(set(bin_dir.iterdir()) - own)
    build_dotnet(
        in_repo,
        only_one(in_repo, f"*.{godot_platform}.editor.x86_64{suffix}", "Check the glue editor's scons output above."),
        godot_platform,
    )
    for path in glue_editor_files:
        if path.is_dir():
            shutil.rmtree(path)
        else:
            path.unlink()
    print(f"Removed the x86_64 glue editor's {', '.join(path.name for path in glue_editor_files)} from bin/")


def scons_again(in_repo: pathlib.Path, in_settings: dict[str, str], in_extra: list[str] | None = None) -> None:
    """Run the build's own scons command again with some `name=value` words replaced and `in_extra` words added."""
    executable = os.environ["DSL_TOOLCHAIN_EXECUTABLE"]
    words = json.loads(os.environ["DSL_TOOLCHAIN_ARGS"])
    for name, value in in_settings.items():
        matches = [index for index, word in enumerate(words) if word.startswith(f"{name}=")]
        if len(matches) != 1:
            raise SystemExit(
                f"The build's scons command has {len(matches)} `{name}=` words ({words}); expected one. "
                f"Keep exactly one {name}= in the profile's args."
            )
        words[matches[0]] = f"{name}={value}"
    words.extend(in_extra or [])
    print(f"scons again: {executable} {' '.join(words)}")
    subprocess.run([executable, *words], cwd=in_repo, check=True)


def lipo(in_repo: pathlib.Path, in_target: str, in_suffix: str) -> pathlib.Path:
    """Join the arm64 and x86_64 binaries of a target into `<name>.macos.<target>.universal<suffix>`, removing the
    two, as the CI does."""
    parts = [
        only_one(in_repo, f"*.macos.{in_target}.{arch}{in_suffix}", "Check the profile's target and arch args.")
        for arch in MACOS_ARCHES
    ]
    universal = parts[0].with_name(parts[0].name.replace(f".{MACOS_ARCHES[0]}{in_suffix}", f".universal{in_suffix}"))
    subprocess.run(["lipo", "-create", *map(str, parts), "-output", str(universal)], check=True)
    for part in parts:
        part.unlink()
    universal.chmod(0o755)
    return universal


def stamp_info_plist(in_app: pathlib.Path) -> None:
    """Put the branch's version in the .app's Info.plist where the template says 4.3, as the CI's sed does."""
    version = os.environ.get("DSL_VERSION")
    if not version:
        return
    plist = in_app / "Contents" / "Info.plist"
    lines = plist.read_text(encoding="utf-8").splitlines(keepends=True)
    plist.write_text("".join(line.replace("4.3", version, 1) for line in lines), encoding="utf-8")


def macos(in_repo: pathlib.Path, in_entry: blazium_ci.Profile) -> None:
    suffix = ".mono" if in_entry.mono else ""
    bin_dir = in_repo / "bin"
    if in_entry.template:
        # The build ran template_release for arm64; build the other three the CI builds.
        for target in MACOS_TEMPLATE_TARGETS:
            for arch in MACOS_ARCHES:
                if (target, arch) != (MACOS_TEMPLATE_TARGETS[0], MACOS_ARCHES[0]):
                    scons_again(in_repo, {"target": target, "arch": arch})
        app = bin_dir / "macos_template.app"
        shutil.copytree(in_repo / "misc/dist/macos_template.app", app, symlinks=True)
        (app / "Contents" / "MacOS").mkdir(parents=True, exist_ok=True)
        (app / "Contents" / "Resources").mkdir(parents=True, exist_ok=True)
        for target in MACOS_TEMPLATE_TARGETS:
            kind = target[len("template_") :]
            shutil.move(
                str(lipo(in_repo, target, suffix)), app / "Contents" / "MacOS" / f"blazium_macos_{kind}.universal"
            )
    else:
        scons_again(in_repo, {"arch": MACOS_ARCHES[1]})
        universal = lipo(in_repo, "editor", suffix)
        app = bin_dir / ("Blazium_mono.app" if in_entry.mono else "Blazium.app")
        shutil.copytree(in_repo / "misc/dist/macos_tools.app", app, symlinks=True)
        (app / "Contents" / "MacOS").mkdir(parents=True, exist_ok=True)
        if in_entry.mono:
            # The universal editor runs natively on this builder, whichever its architecture.
            build_dotnet(in_repo, universal, "macos")
            shutil.move(str(bin_dir / "GodotSharp"), app / "Contents" / "Resources" / "GodotSharp")
        shutil.move(str(universal), app / "Contents" / "MacOS" / "Blazium")
        stamp_info_plist(app)
    for executable in (app / "Contents" / "MacOS").iterdir():
        executable.chmod(0o755)
    subprocess.run(["xattr", "-cr", str(app)], check=True)
    print(f"Packed {app.relative_to(in_repo)} on {platform.machine()}")


def gradle(in_repo: pathlib.Path, in_task: str, in_env: dict[str, str]) -> None:
    """Run a Gradle task of Blazium's Android project with its wrapper, with no daemon left behind. The lib project
    looks for scons on PATH while Gradle configures it (it never runs it from the command line), so the folder of the
    scons this build ran goes first on PATH."""
    java = in_repo / ANDROID_JAVA
    wrapper = java / ("gradlew.bat" if sys.platform == "win32" else "gradlew")
    env = dict(in_env)
    scons_folder = str(pathlib.Path(os.environ["DSL_TOOLCHAIN_EXECUTABLE"]).parent)
    env["PATH"] = os.pathsep.join([scons_folder, env["PATH"]]) if env.get("PATH") else scons_folder
    print(f"gradlew {in_task}")
    subprocess.run([str(wrapper), "--no-daemon", in_task], cwd=java, env=env, check=True)


def android_editors(in_repo: pathlib.Path, in_name: str) -> None:
    """Pack the editor for each of the CI's editor artifacts into bin/<artifact name>/. With the three keystore
    secrets set, Gradle signs the release editors with that keystore, as in the CI; without any, they are unsigned."""
    signing = blazium_ci.secret_group(blazium_ci.secrets(), ANDROID_SIGNING_KEYS, "Signing the Android editor")
    env = dict(os.environ)
    keystore = pathlib.Path(os.environ["DSL_WORK_DIR"]) / "blazium_editor.keystore"
    if signing is not None:
        keystore.parent.mkdir(parents=True, exist_ok=True)
        keystore.write_bytes(base64.b64decode(signing["GODOT_ANDROID_SIGN_KEYSTORE_BAS64"]))
        env.update(
            GODOT_ANDROID_SIGN_KEYSTORE=str(keystore),
            GODOT_ANDROID_KEYSTORE_ALIAS=signing["GODOT_ANDROID_KEYSTORE_ALIAS"],
            GODOT_ANDROID_SIGN_PASSWORD=signing["GODOT_ANDROID_SIGN_PASSWORD"],
        )
    else:
        print("Signing the Android editor is off (no GODOT_ANDROID_* secrets); the release editors are unsigned.")
    builds = in_repo / ANDROID_EDITOR_BUILDS
    try:
        variants = ("", *blazium_ci.PROFILES[in_name].variants)
        for variant, artifact in zip(variants, blazium_ci.artifacts(in_name)):
            task = ANDROID_EDITOR_TASKS[variant]
            if builds.exists():
                shutil.rmtree(builds)
            gradle(in_repo, task, env)
            apks = sorted(builds.glob("*.apk"))
            if not apks:
                raise SystemExit(
                    f"gradlew {task} exited 0 but wrote no APK in {ANDROID_EDITOR_BUILDS}. Check that "
                    "SCons built the editor's libraries in platform/android/java/lib/libs/tools."
                )
            builds.rename(artifact.content)
            print(f"{artifact.name}: {', '.join(apk.name for apk in apks)}")
    finally:
        keystore.unlink(missing_ok=True)


def android(in_repo: pathlib.Path, in_name: str, in_entry: blazium_ci.Profile) -> None:
    targets = ANDROID_TEMPLATE_TARGETS if in_entry.template else ("editor",)
    for target in targets:
        for arch in ANDROID_ARCHES:
            if (target, arch) != (targets[0], ANDROID_ARCHES[0]):
                scons_again(in_repo, {"target": target, "arch": arch})
    if not in_entry.template:
        android_editors(in_repo, in_name)
        return
    gradle(in_repo, "generateGodotMonoTemplates" if in_entry.mono else "generateGodotTemplates", dict(os.environ))
    apks = sorted((in_repo / "bin").glob("android_*.apk"))
    if not (in_repo / "bin" / "android_source.zip").is_file() or len(apks) != len(ANDROID_TEMPLATE_TARGETS):
        raise SystemExit(
            f"Gradle wrote {[apk.name for apk in apks]} and "
            f"{'an' if (in_repo / 'bin' / 'android_source.zip').is_file() else 'no'} android_source.zip "
            "in bin/; expected a debug and a release APK and android_source.zip. Check its output above."
        )
    print(f"Packed {', '.join(apk.name for apk in apks)} and android_source.zip")


def zip_folder_contents(in_folder: pathlib.Path, in_zip: pathlib.Path) -> None:
    """Zip a folder's contents with its entries at the zip's root, deflated at level 9, as the CI's create_zip.sh."""
    with zipfile.ZipFile(in_zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
        for path in sorted(in_folder.rglob("*")):
            bundle.write(path, path.relative_to(in_folder).as_posix())


def ios(in_repo: pathlib.Path, in_name: str) -> None:
    """Build the other three libraries, pack them and MoltenVK into the Xcode export template, and zip it."""
    libraries = list(IOS_LIBRARIES)
    for target, arch, simulator in libraries[1:]:
        scons_again(in_repo, {"target": target, "arch": arch, "ios_simulator": "yes" if simulator else "no"})
    staging = pathlib.Path(os.environ["DSL_WORK_DIR"]) / "ios_xcode"
    if staging.exists():
        shutil.rmtree(staging)
    shutil.copytree(in_repo / IOS_TEMPLATE, staging, symlinks=True)
    try:
        for (target, arch, simulator), slice_dir in IOS_LIBRARIES.items():
            library = only_one(
                in_repo,
                f"libgodot.ios.{target}.{arch}{'.simulator' if simulator else ''}.a",
                "Check the profile's target, arch and ios_simulator args.",
            )
            shutil.move(str(library), staging / slice_dir / "libgodot.a")
        moltenvk = staging / "MoltenVK.xcframework"
        shutil.copytree(blazium_ci.moltenvk_xcframework(), moltenvk, symlinks=True)
        for moltenvk_slice in moltenvk.iterdir():
            if moltenvk_slice.is_dir() and moltenvk_slice.name.startswith(IOS_MOLTENVK_DROPPED_SLICES):
                shutil.rmtree(moltenvk_slice)
        deliverable = blazium_ci.bin_zip(in_name)
        zip_folder_contents(staging, deliverable)
    finally:
        shutil.rmtree(staging)
    print(
        f"Packed the Xcode export template into {deliverable.relative_to(in_repo)} ({deliverable.stat().st_size} bytes)"
    )


def main() -> None:
    name = blazium_ci.profile()
    if name is None:
        print(f"{os.environ.get('DSL_CONFIGURATION')} is not a .dsl/scons.toml profile; nothing to do after SCons.")
        return
    repo = pathlib.Path(os.environ["DSL_PROJECT_DIR"])
    entry = blazium_ci.PROFILES[name]
    if entry.os == "macos":
        macos(repo, entry)
    elif entry.os == "android":
        android(repo, name, entry)
    elif entry.os == "ios":
        ios(repo, name)
    elif entry.os == "web":
        print(f"{name}: SCons packed bin/; nothing to do after SCons.")
    else:
        windows_or_linux(repo, name, entry)


if __name__ == "__main__":
    main()
