"""Shared by Blazium's DSL build actions: the release settings, the profile table, the secrets, and the calls to
Cerebro and DigitalOcean Spaces. Not a hook itself (its name is no hook name), so DSL never runs it on its own."""

from __future__ import annotations

import base64
import email.utils
import hashlib
import hmac
import json
import os
import pathlib
import shutil
import typing
import urllib.error
import urllib.request

# The release channel stamped into version.py and used in the CDN path (the CI's `external_status`).
CHANNEL = "nightly"
# The engine line in the CDN path (the CI's `engine_reference`).
ENGINE_REFERENCE = "blazium-dev"


class Profile(typing.NamedTuple):
    """A profile of .dsl/scons.toml as the CI knows its job."""

    # The artifact name the CDN and Cerebro know it by, the CI's `<cache-name>`; the channel is appended to it.
    cache_name: str
    # Whether it builds export templates rather than the editor.
    template: bool
    # The architecture Cerebro is told: the profile's own arch on Windows and Linux, `universal` on macOS, `arm64`
    # on Android and iOS, `wasm32` on the web, as the CI tells it.
    arch: str
    # Whether it is a .NET (mono) build.
    mono: bool
    # The CI's `build_os`: `windows`, `macos`, `linux`, `android`, `ios` or `web`.
    os: str
    # The CI's further artifacts of the same job, each `<cache-name>-<channel>-<variant>`: the Android editor for
    # Meta Quest (HorizonOS) and for Pico headsets.
    variants: tuple[str, ...] = ()
    # The first folder of its CDN path, the CI's `DEPLOY_TYPE`, when it is not `os`: `web-editor` for every web build.
    cdn_root: str | None = None


class Artifact(typing.NamedTuple):
    """One tarball the CI publishes for a profile."""

    # `<cache-name>-<channel>[-<variant>]`, the CDN file's stem and the name Cerebro knows.
    name: str
    # The `build_type` Cerebro is told; the CI tells it `Template` for the Meta and Pico editors.
    build_type: str
    # What the tarball holds: a folder's contents, or one file (the macOS or iOS zip).
    content: pathlib.Path


PROFILES = {
    "win-x64-editor": Profile("windows-editor-64bit", False, "x86_64", False, "windows"),
    "win-x64-template-debug": Profile("windows-debug-template-64bit", True, "x86_64", False, "windows"),
    "win-x64-template-release": Profile("windows-template-64bit", True, "x86_64", False, "windows"),
    "win-x86-editor": Profile("windows-editor-32bit", False, "x86_32", False, "windows"),
    "win-x86-template-debug": Profile("windows-debug-template-32bit", True, "x86_32", False, "windows"),
    "win-x86-template-release": Profile("windows-template-32bit", True, "x86_32", False, "windows"),
    "win-x64-editor-mono": Profile("windows-editor-mono-64bit", False, "x86_64", True, "windows"),
    "win-x64-template-debug-mono": Profile("windows-debug-template-mono-64bit", True, "x86_64", True, "windows"),
    "win-x64-template-release-mono": Profile("windows-template-mono-64bit", True, "x86_64", True, "windows"),
    "win-x86-editor-mono": Profile("windows-editor-mono-32bit", False, "x86_32", True, "windows"),
    "win-x86-template-debug-mono": Profile("windows-debug-template-mono-32bit", True, "x86_32", True, "windows"),
    "win-x86-template-release-mono": Profile("windows-template-mono-32bit", True, "x86_32", True, "windows"),
    "win-arm64-editor": Profile("windows-editor-arm64", False, "arm64", False, "windows"),
    "win-arm64-template-debug": Profile("windows-debug-template-arm64", True, "arm64", False, "windows"),
    "win-arm64-template-release": Profile("windows-template-arm64", True, "arm64", False, "windows"),
    "win-arm64-editor-mono": Profile("windows-editor-mono-arm64", False, "arm64", True, "windows"),
    "win-arm64-template-debug-mono": Profile("windows-debug-template-mono-arm64", True, "arm64", True, "windows"),
    "win-arm64-template-release-mono": Profile("windows-template-mono-arm64", True, "arm64", True, "windows"),
    "mac-editor": Profile("macos-editor", False, "universal", False, "macos"),
    "mac-editor-mono": Profile("macos-editor-mono", False, "universal", True, "macos"),
    "mac-templates": Profile("macos-template", True, "universal", False, "macos"),
    "mac-templates-mono": Profile("macos-template-mono", True, "universal", True, "macos"),
    "linux-x64-editor": Profile("linux-editor-64bit", False, "x86_64", False, "linux"),
    "linux-x64-template-debug": Profile("linux-debug-template-64bit", True, "x86_64", False, "linux"),
    "linux-x64-template-release": Profile("linux-template-64bit", True, "x86_64", False, "linux"),
    "linux-x64-editor-mono": Profile("linux-editor-mono-64bit", False, "x86_64", True, "linux"),
    "linux-x64-template-debug-mono": Profile("linux-debug-template-mono-64bit", True, "x86_64", True, "linux"),
    "linux-x64-template-release-mono": Profile("linux-template-mono-64bit", True, "x86_64", True, "linux"),
    "linux-x86-editor": Profile("linux-editor-32bit", False, "x86_32", False, "linux"),
    "linux-x86-template-debug": Profile("linux-debug-template-32bit", True, "x86_32", False, "linux"),
    "linux-x86-template-release": Profile("linux-template-32bit", True, "x86_32", False, "linux"),
    "linux-x86-editor-mono": Profile("linux-editor-mono-32bit", False, "x86_32", True, "linux"),
    "linux-x86-template-debug-mono": Profile("linux-debug-template-mono-32bit", True, "x86_32", True, "linux"),
    "linux-x86-template-release-mono": Profile("linux-template-mono-32bit", True, "x86_32", True, "linux"),
    "linux-arm64-editor": Profile("linux-editor-arm64", False, "arm64", False, "linux"),
    "linux-arm64-template-debug": Profile("linux-debug-template-arm64", True, "arm64", False, "linux"),
    "linux-arm64-template-release": Profile("linux-template-arm64", True, "arm64", False, "linux"),
    "linux-arm64-editor-mono": Profile("linux-editor-mono-arm64", False, "arm64", True, "linux"),
    "linux-arm64-template-debug-mono": Profile("linux-debug-template-mono-arm64", True, "arm64", True, "linux"),
    "linux-arm64-template-release-mono": Profile("linux-template-mono-arm64", True, "arm64", True, "linux"),
    "linux-arm32-editor": Profile("linux-editor-arm32", False, "arm32", False, "linux"),
    "linux-arm32-template-debug": Profile("linux-debug-template-arm32", True, "arm32", False, "linux"),
    "linux-arm32-template-release": Profile("linux-template-arm32", True, "arm32", False, "linux"),
    "linux-arm32-editor-mono": Profile("linux-editor-mono-arm32", False, "arm32", True, "linux"),
    "linux-arm32-template-debug-mono": Profile("linux-debug-template-mono-arm32", True, "arm32", True, "linux"),
    "linux-arm32-template-release-mono": Profile("linux-template-mono-arm32", True, "arm32", True, "linux"),
    "android-editor": Profile("android-editor", False, "arm64", False, "android", ("meta", "pico")),
    "android-templates": Profile("android-template", True, "arm64", False, "android"),
    "android-templates-mono": Profile("android-template-mono", True, "arm64", True, "android"),
    "ios-templates": Profile("ios-template", True, "arm64", False, "ios"),
    "ios-templates-mono": Profile("ios-template-mono", True, "arm64", True, "ios"),
    "web-editor": Profile("web-editor", False, "wasm32", False, "web", cdn_root="web-editor"),
    **{
        name: Profile(name, True, "wasm32", False, "web", cdn_root="web-editor")
        for name in (
            "web-template",
            "web-nothreads-template",
            "web-debug-template",
            "web-nothreads-debug-template",
            "web-dlink-template",
            "web-nothreads-dlink-template",
            "web-dlink-debug-template",
            "web-nothreads-dlink-debug-template",
        )
    },
}

# The 7-Zip whose console 7za packs the web export templates' zips (Blazium's platform/web needs 7z or 7za on PATH),
# 7-Zip's own release, checked by the SHA-256 GitHub publishes for it.
SEVENZIP_VERSION = "26.06"
SEVENZIP_URL = f"https://github.com/ip7z/7zip/releases/download/{SEVENZIP_VERSION}/7z2606-extra.7z"
SEVENZIP_SHA256 = "396c180f12d2247c24b0b1fcd482c6fc2a2700f61211ffede1061dd971f5e104"

# The MoltenVK the iOS export template carries, the release the CI downloads, checked by its SHA-256.
MOLTENVK_RELEASE = "vulkan-sdk-1.3.283.0-2"
MOLTENVK_URL = f"https://github.com/godotengine/moltenvk-osxcross/releases/download/{MOLTENVK_RELEASE}/MoltenVK-all.tar"
MOLTENVK_SHA256 = "a44131d70f4cfc90847767f4a16682d2a82f5460272ad11067ed8e42943e6d0a"

# The architectures whose Windows and Linux editors the builders run, which are x86_64.
BUILDER_ARCHES = {"windows": ("x86_64", "x86_32"), "linux": ("x86_64",)}

SPACES_KEYS = ("DO_ACCESS_KEY", "DO_SECRET_KEY", "DO_SPACE_NAME", "DO_SPACE_REGION", "CDN_URL")
CEREBRO_KEYS = ("CEREBRO_URL", "BLAZIUM_AUTH")
HTTP_TIMEOUT_SECONDS = 120
# LunarG's download server answers Python's default User-Agent (`Python-urllib/<version>`) with 403 Forbidden.
USER_AGENT = "blazium-dsl-build-actions"
CEREBRO_STARTED_MARKER = "blazium_cerebro_started.json"


def profile() -> str | None:
    """The .dsl/scons.toml profile this build runs, read from its configuration name (`profile-<name>-<flavor>`, or
    `preset-<name>-<platform>-release` on a branch whose configurations follow detection), or None for a configuration
    that is not one of PROFILES."""
    configuration = os.environ.get("DSL_CONFIGURATION", "")
    matches = [name for name in PROFILES if configuration.startswith((f"profile-{name}-", f"preset-{name}-"))]
    return max(matches, key=len) if matches else None


def artifact_name(in_profile: str) -> str:
    """The CI's artifact name for a profile: `<cache-name>-<channel>`."""
    return f"{PROFILES[in_profile].cache_name}-{CHANNEL}"


def cdn_folder(in_profile: str) -> str:
    """The folder in the Space and on the CDN, as the CI's `out_dir`: `<cdn_root or os>/<line>/<channel>[/template]`."""
    entry = PROFILES[in_profile]
    return f"{entry.cdn_root or entry.os}/{ENGINE_REFERENCE}/{CHANNEL}" + ("/template" if entry.template else "")


def artifacts(in_profile: str) -> list[Artifact]:
    """The tarballs the CI publishes for a profile: bin/ (macOS: the zip of the .app; iOS: the zip of the Xcode
    template); the Android editor's three, one folder of bin/ each, which post_build.py fills."""
    entry = PROFILES[in_profile]
    bin_dir = pathlib.Path(os.environ["DSL_PROJECT_DIR"]) / "bin"
    build_type = "Template" if entry.template else "Editor"
    if entry.os in ("macos", "ios"):
        return [Artifact(artifact_name(in_profile), build_type, bin_zip(in_profile))]
    if not entry.variants:
        return [Artifact(artifact_name(in_profile), build_type, bin_dir)]
    names = [artifact_name(in_profile)] + [f"{artifact_name(in_profile)}-{variant}" for variant in entry.variants]
    return [
        Artifact(name, build_type if index == 0 else "Template", bin_dir / name) for index, name in enumerate(names)
    ]


def bin_zip(in_profile: str) -> pathlib.Path:
    """The zip in bin/ that is a macOS or iOS profile's deliverable and post_archive publishes, named as the CI names
    it: the macOS .app's, which pre_archive makes, or the iOS Xcode template's, which post_build makes."""
    name = "Blazium_macos.universal.zip" if not PROFILES[in_profile].template else f"{artifact_name(in_profile)}.zip"
    return pathlib.Path(os.environ["DSL_PROJECT_DIR"]) / "bin" / name


def moltenvk_xcframework() -> pathlib.Path:
    """Where pre_build installs the pinned MoltenVK.xcframework that post_build puts in the iOS Xcode template: the
    build account's ~/.blazium, which stays between builds."""
    return pathlib.Path.home() / ".blazium" / "build_deps" / f"MoltenVK-{MOLTENVK_RELEASE}" / "MoltenVK.xcframework"


def secrets() -> dict[str, str]:
    """The project's build action secrets; empty when the project has none."""
    path = os.environ.get("DSL_SECRETS_FILE")
    return json.loads(pathlib.Path(path).read_text(encoding="utf-8")) if path else {}


def secret_group(in_secrets: dict[str, str], in_keys: tuple[str, ...], in_purpose: str) -> dict[str, str] | None:
    """The values of `in_keys` when every one is set, None when none is; a partial set fails the build."""
    present = [key for key in in_keys if in_secrets.get(key)]
    if not present:
        return None
    missing = [key for key in in_keys if key not in present]
    if missing:
        raise SystemExit(
            f"{in_purpose} needs the build action secrets {', '.join(in_keys)}; "
            f"{', '.join(missing)} not set. Set them in the project's build action secrets, "
            f"or remove {', '.join(present)} to turn {in_purpose} off."
        )
    return {key: in_secrets[key] for key in in_keys}


def download(in_url: str, in_file: pathlib.Path) -> None:
    """Download a URL into a file."""
    print(f"Downloading {in_url}")
    request = urllib.request.Request(in_url, headers={"User-Agent": USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT_SECONDS) as response, in_file.open("wb") as out:
            shutil.copyfileobj(response, out)
    except urllib.error.HTTPError as error:
        raise SystemExit(
            f"Download of {in_url} answered HTTP {error.code} {error.reason}. Check that the URL still "
            "exists; the build needs it."
        )
    except urllib.error.URLError as error:
        raise SystemExit(
            f"Download of {in_url} could not reach the server: {error.reason}. Check the builder's network."
        )


def cerebro_post(in_cerebro: dict[str, str], in_path: str, in_body: dict[str, object] | None) -> None:
    """POST to Cerebro's engine build API; fail the build unless it answers 2xx with `success` true."""
    url = in_cerebro["CEREBRO_URL"].rstrip("/") + in_path
    data = json.dumps(in_body).encode("utf-8") if in_body is not None else None
    request = urllib.request.Request(
        url,
        data=data,
        method="POST",
        headers={"Content-Type": "application/json", "BLAZIUM_AUTH": in_cerebro["BLAZIUM_AUTH"]},
    )
    try:
        with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT_SECONDS) as response:
            status, text = response.status, response.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as error:
        status, text = error.code, error.read().decode("utf-8", "replace")
    except urllib.error.URLError as error:
        raise SystemExit(
            f"Cerebro POST {in_path} could not reach {url}: {error.reason}. Check CEREBRO_URL and that Cerebro is up."
        )
    print(f"Cerebro POST {in_path}: HTTP {status} {text[:500]}")
    try:
        succeeded = 200 <= status < 300 and json.loads(text).get("success") is True
    except (ValueError, AttributeError):
        succeeded = False
    if not succeeded:
        raise SystemExit(f"Cerebro POST {in_path} answered HTTP {status} without success: {text[:500]}")


def v2_signature(in_secret: str, in_string_to_sign: str) -> str:
    """AWS signature version 2: base64 of HMAC-SHA1 of the string to sign."""
    return base64.b64encode(
        hmac.new(in_secret.encode("utf-8"), in_string_to_sign.encode("utf-8"), hashlib.sha1).digest()
    ).decode("ascii")


def spaces_put(in_spaces: dict[str, str], in_file: pathlib.Path, in_key: str) -> None:
    """Upload a file to the DigitalOcean Space as a public object, signed with AWS signature v2 as the CI's
    multi-do-upload does."""
    space, region = in_spaces["DO_SPACE_NAME"], in_spaces["DO_SPACE_REGION"]
    content_type = "application/gzip"
    date = email.utils.formatdate(usegmt=True)
    amz = {"x-amz-acl": "public-read", "x-amz-storage-class": "STANDARD"}
    to_sign = "\n".join([
        "PUT",
        "",
        content_type,
        date,
        *(f"{k}:{v}" for k, v in sorted(amz.items())),
        f"/{space}/{in_key}",
    ])
    signature = v2_signature(in_spaces["DO_SECRET_KEY"], to_sign)
    url = f"https://{space}.{region}.digitaloceanspaces.com/{in_key}"
    size = in_file.stat().st_size
    with in_file.open("rb") as body:
        request = urllib.request.Request(
            url,
            data=body,
            method="PUT",
            headers={
                "Date": date,
                "Content-Type": content_type,
                "Content-Length": str(size),
                "Authorization": f"AWS {in_spaces['DO_ACCESS_KEY']}:{signature}",
                **amz,
            },
        )
        try:
            with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT_SECONDS) as response:
                status = response.status
        except urllib.error.HTTPError as error:
            raise SystemExit(
                f"Upload of {in_file.name} to {url} answered HTTP {error.code}: "
                f"{error.read().decode('utf-8', 'replace')[:500]}. Check the DO_* secrets."
            )
        except urllib.error.URLError as error:
            raise SystemExit(
                f"Upload of {in_file.name} could not reach {url}: {error.reason}. "
                "Check DO_SPACE_NAME and DO_SPACE_REGION."
            )
    print(f"Uploaded {in_file.name} ({size} bytes) to {url}: HTTP {status}")


def sha256_of(in_file: pathlib.Path) -> str:
    """The file's SHA-256 as lowercase hex."""
    digest = hashlib.sha256()
    with in_file.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def builds_glue_editor(in_profile: str) -> bool:
    """Whether post_build.py generates a .NET editor's C# glue with an x86_64 .NET editor it builds for that: the
    builders cannot run the editor itself (Windows arm64; Linux x86_32, arm64 and arm32, as the Linux builders have
    no i386 libraries). Their CI likewise generates one glue for every architecture."""
    entry = PROFILES[in_profile]
    return (
        entry.mono and not entry.template and entry.os in BUILDER_ARCHES and entry.arch not in BUILDER_ARCHES[entry.os]
    )


def glue_editor_profile() -> pathlib.Path:
    """The SConstruct profile file (`profile=`) pre_build.py writes for that x86_64 editor, with this machine's paths
    for it; SConstruct reads it after custom.py. It is in the job's work folder, which DSL sweeps after each job."""
    return pathlib.Path(os.environ["DSL_WORK_DIR"]) / "blazium_glue_editor.py"


def started_marker() -> pathlib.Path:
    """Where pre_build records that it told Cerebro this job started; DSL sweeps the work folder's loose files
    after each job, so a marker never outlives its job."""
    return pathlib.Path(os.environ["DSL_WORK_DIR"]) / CEREBRO_STARTED_MARKER
