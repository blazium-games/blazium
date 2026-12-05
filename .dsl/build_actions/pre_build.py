"""Before SCons runs: stamp version.py, install the build dependencies once per machine (Windows: D3D12, ANGLE and
Mesa; macOS: the Vulkan SDK; Linux: Godot's Linux SDK; Android: the Swappy frame pacing libraries; iOS: MoltenVK;
web: 7-Zip), clear the outputs of the previous build, write custom.py with this machine's paths, and tell Cerebro the
build started.

Replaces the CI's set-repos-version, install_d3d12_sdk_windows.py, ANGLE and Mesa download,
install_vulkan_sdk_macos.sh, godot-swappy download, MoltenVK download, install_7z.sh and cerebro-started steps. DSL
provisions the Android SDK, NDK and JDK that platform/android/java/app/config.gradle declares, as the CI's setup-java
and setup-android did, chooses the Xcode of an iOS build (its DEVELOPER_DIR), as the CI's `Select Xcode` did, and
installs Emscripten 3.1.64 for a web build (EMSDK and emcc on PATH), as the CI's setup-emsdk did. The working folder
is the SConstruct's folder, the repository root."""

from __future__ import annotations

import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

import blazium_ci

ANGLE_RELEASE = "https://github.com/godotengine/godot-angle-static/releases/download/chromium/6601.2"
ANGLE_FOLDER = "angle-chromium-6601.2"
MESA_RELEASE = "https://github.com/godotengine/godot-nir-static/releases/download/23.1.9-1"
MESA_FOLDER = "mesa-23.1.9-1"
ARCHES = ("x86_64", "x86_32")
# The Vulkan SDK the macOS builds link MoltenVK from; the CI took LunarG's latest on each run.
VULKAN_SDK_VERSION = "1.4.363.1"
VULKAN_SDK_URL = (
    f"https://sdk.lunarg.com/sdk/download/{VULKAN_SDK_VERSION}/mac/vulkansdk-macos-{VULKAN_SDK_VERSION}.zip"
)
SCONS_CACHE_LIMIT_GIB = 20
D3D12_INSTALLER = pathlib.Path("misc/scripts/install_d3d12_sdk_windows.py")
# The Swappy frame pacing libraries `swappy=yes` links, the release the CI downloads, checked by its SHA-256.
SWAPPY_VERSION = "v2023.3.0.0"
SWAPPY_URL = f"https://github.com/godotengine/godot-swappy/releases/download/{SWAPPY_VERSION}/godot-swappy.7z"
SWAPPY_SHA256 = "3308ee3f1cc5960716962bb913fe4d77c79c9af623179e0832d2beb17d6905c2"
SWAPPY_DIR = pathlib.Path("thirdparty/swappy-frame-pacing")
ANDROID_ABIS = ("arm64-v8a", "armeabi-v7a", "x86", "x86_64")
# Where SCons puts the Android native libraries Gradle packs; Gradle packs every one it finds.
ANDROID_LIBS = pathlib.Path("platform/android/java/lib/libs")
# The folder of the MoltenVK release that holds the static xcframework the iOS export template carries.
MOLTENVK_XCFRAMEWORK_IN_RELEASE = "MoltenVK/MoltenVK/static/MoltenVK.xcframework"
# Godot's own Linux SDK (godotengine/buildroot): GCC 15.2 with a glibc 2.34 sysroot, checked by the SHA-256 GitHub
# publishes for it. Linux binaries built with it start on any distribution with glibc 2.34 or newer, as the CI's
# Ubuntu 22.04 builds did (glibc 2.35); a builder's own GCC links them against the builder's newer glibc.
LINUX_SDK_RELEASE = "godot-2026.05.x-1"
LINUX_SDK_FOLDER = "x86_64-godot-linux-gnu_sdk-buildroot"
LINUX_SDK_URL = (
    f"https://github.com/godotengine/buildroot/releases/download/{LINUX_SDK_RELEASE}/{LINUX_SDK_FOLDER}.tar.bz2"
)
LINUX_SDK_SHA256 = "9ecde61f7d500ffbd8cffddef3149a01984802c033ca19935d25e28293f34bb8"


def stamp_version(in_repo: pathlib.Path) -> None:
    """Set version.py's external_* fields, as the CI's set-repos-version does: the three-part version from the
    branch's DSL version when it has one, the channel and the commit."""
    path = in_repo / "version.py"
    text = path.read_text(encoding="utf-8")
    fields = {"external_status": f'"{blazium_ci.CHANNEL}"', "external_sha": f'"{os.environ["DSL_COMMIT"]}"'}
    version = os.environ.get("DSL_VERSION")
    if version:
        parts = version.split(".")
        if len(parts) != 3 or not all(part.isdigit() for part in parts):
            raise SystemExit(
                f"The branch's version {version!r} is not three numbers (MAJOR.MINOR.PATCH), which "
                "version.py's external_major, external_minor and external_patch need. Set the "
                "branch's version in Build Stream to three numbers, as 0.6.0, or clear it to keep "
                "version.py's own."
            )
        major, minor, patch = (str(int(part)) for part in parts)
        fields.update(external_major=major, external_minor=minor, external_patch=patch)
    for name, value in fields.items():
        text, count = re.subn(rf"^{name} = .*$", f"{name} = {value}", text, flags=re.MULTILINE)
        if count != 1:
            raise SystemExit(f"version.py has {count} lines `{name} = ...`; expected exactly one.")
    path.write_text(text, encoding="utf-8")
    print(f"version.py: {', '.join(f'{k} = {v}' for k, v in fields.items())}")


def install_d3d12(in_repo: pathlib.Path, in_deps_home: pathlib.Path) -> None:
    """Run the repository's D3D12 SDK installer when this machine has not run this exact installer yet. It installs
    into %LOCALAPPDATA%\\Godot\\build_deps, which stays between builds of this organization."""
    installer = in_repo / D3D12_INSTALLER
    digest = hashlib.sha256(installer.read_bytes()).hexdigest()
    stamp = in_deps_home / "Godot" / "build_deps" / ".dsl_installer_sha256"
    if stamp.is_file() and stamp.read_text(encoding="utf-8").strip() == digest:
        print(f"D3D12 SDK components already installed by this installer ({digest[:12]}).")
        return
    subprocess.run([sys.executable, str(installer)], cwd=in_repo, check=True)
    stamp.write_text(digest, encoding="utf-8")


def install_zips(in_root: pathlib.Path, in_folder: str, in_urls: list[str]) -> pathlib.Path:
    """Download and extract the zips into `<root>/<folder>` once; the folder is renamed into place only when every
    zip extracted, so a cut download leaves nothing that looks installed, and the staging folder goes either way."""
    target = in_root / in_folder
    if target.is_dir():
        print(f"{in_folder} already installed.")
        return target
    in_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{in_folder}.", dir=in_root) as staging_name:
        staging = pathlib.Path(staging_name)
        extracted = staging / in_folder
        for url in in_urls:
            archive = staging / url.rsplit("/", 1)[1]
            blazium_ci.download(url, archive)
            with zipfile.ZipFile(archive) as bundle:
                bundle.extractall(extracted)
        extracted.rename(target)
    return target


def install_vulkan_sdk(in_root: pathlib.Path) -> pathlib.Path:
    """Install the pinned Vulkan SDK into `<root>/VulkanSDK-<version>` once, with LunarG's installer in unattended
    mode; it is installed under a staging name and renamed into place only when it finished, and the staging folder
    goes either way."""
    target = in_root / f"VulkanSDK-{VULKAN_SDK_VERSION}"
    if (target / "macOS" / "lib" / "MoltenVK.xcframework").is_dir():
        print(f"Vulkan SDK {VULKAN_SDK_VERSION} already installed.")
        return target
    in_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".VulkanSDK-{VULKAN_SDK_VERSION}.", dir=in_root) as staging_name:
        staging = pathlib.Path(staging_name)
        archive = staging / "vulkan-sdk.zip"
        blazium_ci.download(VULKAN_SDK_URL, archive)
        # ditto keeps the installer app's executable bits and symlinks, which zipfile drops.
        subprocess.run(["ditto", "-x", "-k", str(archive), str(staging)], check=True)
        installer = (
            staging
            / f"vulkansdk-macOS-{VULKAN_SDK_VERSION}.app"
            / "Contents"
            / "MacOS"
            / f"vulkansdk-macOS-{VULKAN_SDK_VERSION}"
        )
        if not installer.is_file():
            raise SystemExit(
                f"The Vulkan SDK download {VULKAN_SDK_URL} holds no {installer.relative_to(staging)}; "
                "LunarG changed its layout. Update VULKAN_SDK_VERSION and this step together."
            )
        sdk = staging / "sdk"
        subprocess.run(
            [
                str(installer),
                "--root",
                str(sdk),
                "--accept-licenses",
                "--default-answer",
                "--confirm-command",
                "install",
            ],
            check=True,
        )
        if not (sdk / "macOS" / "lib" / "MoltenVK.xcframework").is_dir():
            raise SystemExit(f"The Vulkan SDK installer exited 0 but {sdk}/macOS/lib/MoltenVK.xcframework is missing.")
        sdk.rename(target)
    return target


def libarchive_tar() -> str:
    """A tar that reads 7z (libarchive's): Windows' own tar.exe, never Git's GNU tar; macOS's tar; bsdtar elsewhere."""
    if sys.platform == "win32":
        return str(pathlib.Path(os.environ["SystemRoot"]) / "System32" / "tar.exe")
    return "tar" if sys.platform == "darwin" else "bsdtar"


def install_swappy(in_repo: pathlib.Path, in_deps: pathlib.Path) -> None:
    """Extract the pinned Swappy release into `<deps>/godot-swappy-<version>` once (renamed into place only when
    complete), then copy its four libraries into the checkout's thirdparty/, where SCons looks for them."""
    source = in_deps / f"godot-swappy-{SWAPPY_VERSION}"
    if not all((source / abi / "libswappy_static.a").is_file() for abi in ANDROID_ABIS):
        in_deps.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=f".godot-swappy-{SWAPPY_VERSION}.", dir=in_deps) as staging_name:
            staging = pathlib.Path(staging_name)
            archive = staging / "godot-swappy.7z"
            blazium_ci.download(SWAPPY_URL, archive)
            digest = blazium_ci.sha256_of(archive)
            if digest != SWAPPY_SHA256:
                raise SystemExit(
                    f"{SWAPPY_URL} has SHA-256 {digest}, not the pinned {SWAPPY_SHA256}. The release "
                    "changed; check it, then update SWAPPY_SHA256."
                )
            extracted = staging / "extracted"
            extracted.mkdir()
            subprocess.run([libarchive_tar(), "-xf", str(archive), "-C", str(extracted)], check=True)
            missing = [abi for abi in ANDROID_ABIS if not (extracted / abi / "libswappy_static.a").is_file()]
            if missing:
                raise SystemExit(f"{SWAPPY_URL} holds no libswappy_static.a for {', '.join(missing)}.")
            if source.exists():
                shutil.rmtree(source)
            extracted.rename(source)
    for abi in ANDROID_ABIS:
        (in_repo / SWAPPY_DIR / abi).mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / abi / "libswappy_static.a", in_repo / SWAPPY_DIR / abi / "libswappy_static.a")
    print(f"Swappy {SWAPPY_VERSION} in {SWAPPY_DIR}.")


def install_moltenvk() -> None:
    """Extract the pinned MoltenVK release's static MoltenVK.xcframework to blazium_ci.moltenvk_xcframework() once;
    it is renamed into place only when complete, and the staging folder goes either way."""
    target = blazium_ci.moltenvk_xcframework()
    if (target / "Info.plist").is_file():
        print(f"MoltenVK {blazium_ci.MOLTENVK_RELEASE} already installed.")
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{target.name}.", dir=target.parent) as staging_name:
        staging = pathlib.Path(staging_name)
        archive = staging / "MoltenVK-all.tar"
        blazium_ci.download(blazium_ci.MOLTENVK_URL, archive)
        digest = blazium_ci.sha256_of(archive)
        if digest != blazium_ci.MOLTENVK_SHA256:
            raise SystemExit(
                f"{blazium_ci.MOLTENVK_URL} has SHA-256 {digest}, not the pinned "
                f"{blazium_ci.MOLTENVK_SHA256}. The release changed; check it, then update "
                "MOLTENVK_SHA256."
            )
        subprocess.run(
            [libarchive_tar(), "-xf", str(archive), "-C", str(staging), MOLTENVK_XCFRAMEWORK_IN_RELEASE], check=True
        )
        extracted = staging / MOLTENVK_XCFRAMEWORK_IN_RELEASE
        if not (extracted / "Info.plist").is_file():
            raise SystemExit(
                f"{blazium_ci.MOLTENVK_URL} holds no {MOLTENVK_XCFRAMEWORK_IN_RELEASE}/Info.plist; the "
                "release changed its layout. Update MOLTENVK_RELEASE and this step together."
            )
        if target.exists():
            shutil.rmtree(target)
        extracted.rename(target)
    print(f"MoltenVK {blazium_ci.MOLTENVK_RELEASE} in {target}.")


def install_7za(in_deps: pathlib.Path) -> pathlib.Path:
    """Extract the pinned 7-Zip release into `<deps>/7zip-<version>` once (renamed into place only when complete);
    return the folder of its 64-bit console 7za.exe."""
    target = in_deps / f"7zip-{blazium_ci.SEVENZIP_VERSION}"
    folder = target / "x64"
    if (folder / "7za.exe").is_file():
        print(f"7-Zip {blazium_ci.SEVENZIP_VERSION} already installed.")
        return folder
    in_deps.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{target.name}.", dir=in_deps) as staging_name:
        staging = pathlib.Path(staging_name)
        archive = staging / blazium_ci.SEVENZIP_URL.rsplit("/", 1)[1]
        blazium_ci.download(blazium_ci.SEVENZIP_URL, archive)
        digest = blazium_ci.sha256_of(archive)
        if digest != blazium_ci.SEVENZIP_SHA256:
            raise SystemExit(
                f"{blazium_ci.SEVENZIP_URL} has SHA-256 {digest}, not the pinned "
                f"{blazium_ci.SEVENZIP_SHA256}. The release changed; check it, then update "
                "SEVENZIP_SHA256."
            )
        extracted = staging / "extracted"
        extracted.mkdir()
        subprocess.run([libarchive_tar(), "-xf", str(archive), "-C", str(extracted)], check=True)
        if not (extracted / "x64" / "7za.exe").is_file():
            raise SystemExit(
                f"{blazium_ci.SEVENZIP_URL} holds no x64/7za.exe; the release changed its layout. "
                "Update SEVENZIP_VERSION and this step together."
            )
        if target.exists():
            shutil.rmtree(target)
        extracted.rename(target)
    print(f"7-Zip {blazium_ci.SEVENZIP_VERSION} in {target}.")
    return folder


def install_linux_sdk(in_deps: pathlib.Path) -> pathlib.Path:
    """Install Godot's pinned Linux SDK into `<deps>/<folder>-<release>` once; return its bin folder. Builds of this
    organization may run at once on one builder, so the install holds a lock. The SDK is extracted under a staging
    name, renamed into place, relocated there (its relocate-sdk.sh rewrites the paths it was built in to where it
    lies, so it runs where the SDK stays) and marked complete last; a folder without the mark is a cut install,
    which is removed and installed again."""
    import fcntl  # Linux only; these build actions also run on Windows, which has no fcntl.

    target = in_deps / f"{LINUX_SDK_FOLDER}-{LINUX_SDK_RELEASE}"
    complete = target / ".dsl_installed"
    in_deps.mkdir(parents=True, exist_ok=True)
    with (in_deps / f"{target.name}.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if complete.is_file() and complete.read_text(encoding="utf-8") == LINUX_SDK_SHA256:
            print(f"Linux SDK {LINUX_SDK_RELEASE} already installed.")
            return target / "bin"
        # Under the lock no other build is installing, so a staging folder here was left by a killed one.
        for leftover in [target, *in_deps.glob(f".{target.name}.*")]:
            if leftover.exists():
                shutil.rmtree(leftover)
        with tempfile.TemporaryDirectory(prefix=f".{target.name}.", dir=in_deps) as staging_name:
            staging = pathlib.Path(staging_name)
            archive = staging / f"{LINUX_SDK_FOLDER}.tar.bz2"
            blazium_ci.download(LINUX_SDK_URL, archive)
            digest = blazium_ci.sha256_of(archive)
            if digest != LINUX_SDK_SHA256:
                raise SystemExit(
                    f"{LINUX_SDK_URL} has SHA-256 {digest}, not the pinned {LINUX_SDK_SHA256}. The release "
                    "changed; check it, then update LINUX_SDK_SHA256."
                )
            with tarfile.open(archive, "r:bz2") as bundle:
                bundle.extractall(staging, filter="data")
            extracted = staging / LINUX_SDK_FOLDER
            if not (extracted / "relocate-sdk.sh").is_file():
                raise SystemExit(
                    f"{LINUX_SDK_URL} holds no {LINUX_SDK_FOLDER}/relocate-sdk.sh; the release changed its "
                    "layout. Update LINUX_SDK_RELEASE and this step together."
                )
            extracted.rename(target)
        subprocess.run([str(target / "relocate-sdk.sh")], cwd=target, check=True)
        complete.write_text(LINUX_SDK_SHA256, encoding="utf-8")
    print(f"Linux SDK {LINUX_SDK_RELEASE} in {target}.")
    return target / "bin"


def write_custom_py(
    in_repo: pathlib.Path,
    in_paths: dict[str, pathlib.Path],
    in_cache: pathlib.Path,
    in_tool_dirs: list[pathlib.Path],
    in_compile_with_tool_dirs: bool,
) -> None:
    """Write custom.py, which Godot's SConstruct reads before the command line. It holds this machine's paths
    only: the build's own flags are the profile's command line, since SConstruct reads some (debug_symbols,
    optimize) from the command line alone. `in_tool_dirs` go first on the PATH of the SCons process, which looks
    some tools up there (7-Zip). With `in_compile_with_tool_dirs`, SConstruct also copies that PATH into the
    environment it runs its compilers, archiver and linker in (`import_env_vars`), so they are the tool folders'
    own; it applies `import_env_vars` after reading this file and before it looks the compilers up."""
    lines = [
        "# Written by .dsl/build_actions/pre_build.py for this build; never committed (custom.py is ignored).",
        "import os",
        "# methods.get_version_info reads BUILD_NAME from the environment; SCons runs this file in its own process.",
        'os.environ["BUILD_NAME"] = "blazium"',
        *(f'os.environ["PATH"] = {str(folder)!r} + os.pathsep + os.environ["PATH"]' for folder in in_tool_dirs),
        *(['import_env_vars = "PATH"'] if in_compile_with_tool_dirs else []),
        *(f"{name} = {str(path)!r}" for name, path in in_paths.items()),
        f"cache_path = {str(in_cache)!r}",
        f'cache_limit = "{SCONS_CACHE_LIMIT_GIB}"',
    ]
    (in_repo / "custom.py").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("custom.py:\n" + "\n".join(lines))


def tell_cerebro_started() -> None:
    """Tell Cerebro this artifact's build started, as the CI's cerebro-started does; the run is the DSL build."""
    cerebro = blazium_ci.secret_group(blazium_ci.secrets(), blazium_ci.CEREBRO_KEYS, "Cerebro notification")
    name = blazium_ci.profile()
    if cerebro is None or name is None:
        print("Cerebro: not told (no CEREBRO_URL/BLAZIUM_AUTH secrets, or the configuration is not a profile).")
        return
    entry = blazium_ci.PROFILES[name]
    for artifact in blazium_ci.artifacts(name):
        blazium_ci.cerebro_post(
            cerebro,
            "/api/v1/enginebuilds",
            {
                "name": artifact.name,
                "run_id": os.environ["DSL_BUILD_UUID"],
                "build_type": artifact.build_type,
                "mono": entry.mono,
                "deploy_type": blazium_ci.CHANNEL,
                "branch": os.environ["DSL_BRANCH"],
                "build_os": entry.os,
                "checksum": os.environ["DSL_COMMIT"],
                "build_sha": os.environ["DSL_COMMIT"],
                "arch": entry.arch,
                "production": False,
                **({"version": os.environ["DSL_VERSION"]} if os.environ.get("DSL_VERSION") else {}),
            },
        )
    blazium_ci.started_marker().write_text(json.dumps({"job": os.environ["DSL_JOB_UUID"]}), encoding="utf-8")


def windows_dependencies(in_repo: pathlib.Path) -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Install D3D12, ANGLE and Mesa; return the custom.py paths and the SCons cache folder."""
    local_app_data = os.environ.get("LOCALAPPDATA")
    if not local_app_data:
        raise SystemExit(
            "LOCALAPPDATA is not set, so the D3D12 installer and SConstruct would disagree on where "
            "the dependencies are. Check the builder's account environment."
        )
    deps_home = pathlib.Path(local_app_data)
    install_d3d12(in_repo, deps_home)
    deps = deps_home / "Blazium" / "build_deps"
    angle = install_zips(
        deps, ANGLE_FOLDER, [f"{ANGLE_RELEASE}/godot-angle-static-{arch}-msvc-release.zip" for arch in ARCHES]
    )
    mesa = install_zips(
        deps, MESA_FOLDER, [f"{MESA_RELEASE}/godot-nir-static-{arch}-msvc-release.zip" for arch in ARCHES]
    )
    return {"angle_libs": angle, "mesa_libs": mesa}, deps_home / "Blazium" / "scons_cache"


def macos_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Install the Vulkan SDK into the build account's home; return the custom.py paths and the SCons cache folder."""
    home = pathlib.Path.home() / ".blazium"
    return {"vulkan_sdk_path": install_vulkan_sdk(home / "build_deps")}, home / "scons_cache"


def android_dependencies(in_repo: pathlib.Path) -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Put Swappy into the checkout and clear the native libraries of an earlier build; return the SCons cache
    folder. The build account's %LOCALAPPDATA%\\Blazium on Windows, ~/.blazium elsewhere."""
    local_app_data = os.environ.get("LOCALAPPDATA")
    home = (
        pathlib.Path(local_app_data) / "Blazium"
        if os.name == "nt" and local_app_data
        else pathlib.Path.home() / ".blazium"
    )
    install_swappy(in_repo, home / "build_deps")
    # A kept workspace keeps an earlier build's libraries, which Gradle would pack into this build's APKs.
    if (in_repo / ANDROID_LIBS).exists():
        shutil.rmtree(in_repo / ANDROID_LIBS)
    return {}, home / "scons_cache"


def ios_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Install MoltenVK into the build account's home; return the custom.py paths and the SCons cache folder. The
    toolchain is the Xcode DSL chose for this build (DEVELOPER_DIR), never Blazium's default /Applications/Xcode.app;
    SCons finds the iOS SDK in it with xcrun."""
    developer_dir = os.environ.get("DEVELOPER_DIR")
    if not developer_dir:
        raise SystemExit(
            "DEVELOPER_DIR is not set, so this iOS build has no Xcode to build with. DSL sets it to the "
            "Xcode it chose for an iOS configuration; check that the configuration's platform is ios."
        )
    toolchain = pathlib.Path(developer_dir) / "Toolchains" / "XcodeDefault.xctoolchain"
    if not (toolchain / "usr" / "bin" / "clang").is_file():
        raise SystemExit(
            f"DEVELOPER_DIR is {developer_dir}, which holds no Toolchains/XcodeDefault.xctoolchain/usr/"
            "bin/clang. Check that it is an Xcode's Contents/Developer folder."
        )
    install_moltenvk()
    return {"IOS_TOOLCHAIN_PATH": toolchain}, pathlib.Path.home() / ".blazium" / "scons_cache"


def web_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path, list[pathlib.Path]]:
    """Install 7-Zip, which packs the export templates' zips; return the custom.py paths, the SCons cache folder and
    7za's folder for SCons's PATH. DSL builds the web on Windows builders, with the Emscripten it installed (EMSDK);
    the cache is the build account's %LOCALAPPDATA%\\Blazium."""
    if not os.environ.get("EMSDK"):
        raise SystemExit(
            "EMSDK is not set, so this web build has no Emscripten. DSL sets it, with emcc on PATH, for a "
            "configuration whose platform is webgl; check the configuration's platform."
        )
    local_app_data = os.environ.get("LOCALAPPDATA")
    if os.name != "nt" or not local_app_data:
        raise SystemExit(
            f"These build actions build the web on Windows builders, where DSL places webgl builds; "
            f"this one is {sys.platform} (LOCALAPPDATA {local_app_data!r})."
        )
    home = pathlib.Path(local_app_data) / "Blazium"
    return {}, home / "scons_cache", [install_7za(home / "build_deps")]


def linux_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path, list[pathlib.Path]]:
    """Install Godot's Linux SDK into the build account's home; return the custom.py paths, the SCons cache folder
    and the SDK's bin folder, whose GCC builds this build. The rest of Godot's build packages are the builder's."""
    home = pathlib.Path.home() / ".blazium"
    return {}, home / "scons_cache", [install_linux_sdk(home / "build_deps")]


def main() -> None:
    repo = pathlib.Path(os.environ["DSL_PROJECT_DIR"])
    stamp_version(repo)
    name = blazium_ci.profile()
    target_os = blazium_ci.PROFILES[name].os if name is not None else None
    tool_dirs: list[pathlib.Path] = []
    compile_with_tool_dirs = False
    if target_os == "web":
        paths, cache, tool_dirs = web_dependencies()
    elif target_os == "android":
        paths, cache = android_dependencies(repo)
    elif target_os == "ios":
        paths, cache = ios_dependencies()
    elif sys.platform == "darwin":
        paths, cache = macos_dependencies()
    elif sys.platform == "win32":
        paths, cache = windows_dependencies(repo)
    elif sys.platform == "linux":
        paths, cache, tool_dirs = linux_dependencies()
        compile_with_tool_dirs = True
    else:
        raise SystemExit(f"These build actions build on Windows, macOS and Linux builders; this one is {sys.platform}.")
    # A kept workspace keeps bin/ from the previous build of any configuration; this build's artifact is bin/.
    if (repo / "bin").exists():
        shutil.rmtree(repo / "bin")
    # SCons creates the cache folder itself but not its parent.
    cache.parent.mkdir(parents=True, exist_ok=True)
    write_custom_py(repo, paths, cache, tool_dirs, compile_with_tool_dirs)
    tell_cerebro_started()


if __name__ == "__main__":
    main()
