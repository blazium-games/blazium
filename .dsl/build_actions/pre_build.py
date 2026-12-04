"""Before SCons runs: stamp version.py, install the build dependencies once per machine (Windows: D3D12, ANGLE and
Mesa; macOS: the Vulkan SDK; Linux: none), clear the outputs of the previous build, write custom.py with this machine's paths,
and tell Cerebro the build started.

Replaces the CI's set-repos-version, install_d3d12_sdk_windows.py, ANGLE and Mesa download,
install_vulkan_sdk_macos.sh and cerebro-started steps. The working folder is the SConstruct's folder, the
repository root."""
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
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
VULKAN_SDK_URL = f"https://sdk.lunarg.com/sdk/download/{VULKAN_SDK_VERSION}/mac/vulkansdk-macos-{VULKAN_SDK_VERSION}.zip"
SCONS_CACHE_LIMIT_GIB = 20
D3D12_INSTALLER = pathlib.Path("misc/scripts/install_d3d12_sdk_windows.py")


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
            raise SystemExit(f"The branch's version {version!r} is not three numbers (MAJOR.MINOR.PATCH), which "
                             "version.py's external_major, external_minor and external_patch need. Set the "
                             "branch's version in Build Stream to three numbers, as 0.6.0, or clear it to keep "
                             "version.py's own.")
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
        installer = staging / f"vulkansdk-macOS-{VULKAN_SDK_VERSION}.app" / "Contents" / "MacOS" / \
            f"vulkansdk-macOS-{VULKAN_SDK_VERSION}"
        if not installer.is_file():
            raise SystemExit(f"The Vulkan SDK download {VULKAN_SDK_URL} holds no {installer.relative_to(staging)}; "
                             "LunarG changed its layout. Update VULKAN_SDK_VERSION and this step together.")
        sdk = staging / "sdk"
        subprocess.run([str(installer), "--root", str(sdk), "--accept-licenses", "--default-answer",
                        "--confirm-command", "install"], check=True)
        if not (sdk / "macOS" / "lib" / "MoltenVK.xcframework").is_dir():
            raise SystemExit(f"The Vulkan SDK installer exited 0 but {sdk}/macOS/lib/MoltenVK.xcframework is "
                             "missing.")
        sdk.rename(target)
    return target


def write_custom_py(in_repo: pathlib.Path, in_paths: dict[str, pathlib.Path], in_cache: pathlib.Path) -> None:
    """Write custom.py, which Godot's SConstruct reads before the command line. It holds this machine's paths
    only: the build's own flags are the profile's command line, since SConstruct reads some (debug_symbols,
    optimize) from the command line alone."""
    lines = [
        "# Written by .dsl/build_actions/pre_build.py for this build; never committed (custom.py is ignored).",
        "import os",
        "# methods.get_version_info reads BUILD_NAME from the environment; SCons runs this file in its own process.",
        'os.environ["BUILD_NAME"] = "blazium"',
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
    blazium_ci.cerebro_post(cerebro, "/api/v1/enginebuilds", {
        "name": blazium_ci.artifact_name(name), "run_id": os.environ["DSL_BUILD_UUID"],
        "build_type": "Template" if entry.template else "Editor", "mono": entry.mono,
        "deploy_type": blazium_ci.CHANNEL, "branch": os.environ["DSL_BRANCH"], "build_os": entry.os,
        "checksum": os.environ["DSL_COMMIT"], "build_sha": os.environ["DSL_COMMIT"], "arch": entry.arch,
        "production": False,
        **({"version": os.environ["DSL_VERSION"]} if os.environ.get("DSL_VERSION") else {}),
    })
    blazium_ci.started_marker().write_text(json.dumps({"job": os.environ["DSL_JOB_UUID"]}), encoding="utf-8")


def windows_dependencies(in_repo: pathlib.Path) -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Install D3D12, ANGLE and Mesa; return the custom.py paths and the SCons cache folder."""
    local_app_data = os.environ.get("LOCALAPPDATA")
    if not local_app_data:
        raise SystemExit("LOCALAPPDATA is not set, so the D3D12 installer and SConstruct would disagree on where "
                         "the dependencies are. Check the builder's account environment.")
    deps_home = pathlib.Path(local_app_data)
    install_d3d12(in_repo, deps_home)
    deps = deps_home / "Blazium" / "build_deps"
    angle = install_zips(deps, ANGLE_FOLDER,
                         [f"{ANGLE_RELEASE}/godot-angle-static-{arch}-msvc-release.zip" for arch in ARCHES])
    mesa = install_zips(deps, MESA_FOLDER,
                        [f"{MESA_RELEASE}/godot-nir-static-{arch}-msvc-release.zip" for arch in ARCHES])
    return {"angle_libs": angle, "mesa_libs": mesa}, deps_home / "Blazium" / "scons_cache"


def macos_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Install the Vulkan SDK into the build account's home; return the custom.py paths and the SCons cache folder."""
    home = pathlib.Path.home() / ".blazium"
    return {"vulkan_sdk_path": install_vulkan_sdk(home / "build_deps")}, home / "scons_cache"


def linux_dependencies() -> tuple[dict[str, pathlib.Path], pathlib.Path]:
    """Nothing to install: DSL's Linux builders have Godot's build packages. Return the SCons cache folder."""
    return {}, pathlib.Path.home() / ".blazium" / "scons_cache"


def main() -> None:
    repo = pathlib.Path(os.environ["DSL_PROJECT_DIR"])
    stamp_version(repo)
    if sys.platform == "darwin":
        paths, cache = macos_dependencies()
    elif sys.platform == "win32":
        paths, cache = windows_dependencies(repo)
    elif sys.platform == "linux":
        paths, cache = linux_dependencies()
    else:
        raise SystemExit(f"These build actions build on Windows, macOS and Linux builders; this one is "
                         f"{sys.platform}.")
    # A kept workspace keeps bin/ from the previous build of any configuration; this build's artifact is bin/.
    if (repo / "bin").exists():
        shutil.rmtree(repo / "bin")
    # SCons creates the cache folder itself but not its parent.
    cache.parent.mkdir(parents=True, exist_ok=True)
    write_custom_py(repo, paths, cache)
    tell_cerebro_started()


if __name__ == "__main__":
    main()
