# Blazium on Dev Stream Labs: Windows, macOS, Linux, Android, iOS and Web build actions

These files move the Windows x86_64, x86_32 and arm64 jobs, with and without .NET, of
`ci_cd/.github/workflows/windows_builds.yml`, the macOS jobs of `macos_builds.yml`, the Linux x86_64, x86_32, arm64
and arm32 jobs of `linux_builds.yml`, the Android jobs of `android_builds.yml`, the iOS jobs of `ios_builds.yml` and the Web jobs of
`web_builds.yml` onto your `blazium` project on Dev Stream Labs (DSL). Each DSL build runs `scons -j<n> <profile args>`
in the repository root, on a Windows builder with MSVC (arm64: llvm-mingw; Android: with the Android SDK, NDK and
JDK; Web: with Emscripten), a Mac with Xcode (macOS and iOS) or a Linux builder with Godot's Linux SDK, and the scripts here do what
the workflows' other steps did.

## What runs when

| File | When | What it does (the workflow step it replaces) |
|---|---|---|
| `.dsl/scons.toml` | read by DSL for each commit | The twelve Windows x86_64 and x86_32 builds as SCons profiles: `win-x64-editor`, `win-x64-template-debug`, `win-x64-template-release`, the same three for `win-x86`, and each of the six again with `-mono` (the workflow's `w/ Mono` jobs: the same arguments plus `module_mono_enabled=yes`). DSL offers each profile as the configurations `profile-<name>-<flavor>` (debug, release and shipping, which SCons builds alike) and, on a branch whose configurations follow detection, selects `preset-<name>-<platform>-release`; the build actions read the profile from either name. The arguments are the workflow's nightly command line (`SCONSFLAGS`, the matrix's `sconsflags`, `DEBUG_SCONSFLAGS`, and the editor crash reporter and analytics flags). The six Windows arm64 builds are `win-arm64-editor`, `win-arm64-template-debug`, `win-arm64-template-release` and each with `-mono`: the workflow's arm64 arguments (`arch=arm64 use_llvm=yes lto=none`) and `use_mingw=yes`, which a Windows host needs to build with llvm-mingw. The four macOS builds are `mac-editor`, `mac-editor-mono`, `mac-templates` and `mac-templates-mono`; each profile's arguments are the arm64 half, and `post_build.py` builds the rest. The six Linux x86_64 builds are `linux-x64-editor`, `linux-x64-template-debug`, `linux-x64-template-release` and each with `-mono`, and the same six for `linux-x86` (x86_32), `linux-arm64` and `linux-arm32`, with the workflow's arguments for each (arm64 and arm32: `lto=none`, without the workflow's `use_llvm=yes`, as Godot's Linux SDKs are GCC). The three Android builds are `android-editor`, `android-templates` and `android-templates-mono`; each profile's arguments are the arm64 build, and `post_build.py` builds the other ABIs. The two iOS builds are `ios-templates` and `ios-templates-mono`; each profile's arguments are the device's `template_release`, and `post_build.py` builds the rest. The nine Web builds are `web-editor` and the eight export templates, named as the workflow's cache names (`web-template`, `web-nothreads-template`, `web-debug-template`, `web-nothreads-debug-template`, and each with `-dlink` after `web` or `web-nothreads`), one profile per workflow job. |
| `.dsl/build_actions/pre_build.py` | before SCons | Stamps `version.py` (`set-repos-version`): `external_major/minor/patch` from the branch's version in DSL, `external_status` from `CHANNEL`, `external_sha` from the commit. Runs `misc/scripts/install_d3d12_sdk_windows.py` once per installer version. Downloads ANGLE `chromium/6601.2` and Mesa `23.1.9-1` (msvc, x86_64 and x86_32) once. For Windows arm64, also installs llvm-mingw `20240619` (ucrt, the build that runs on Windows) and the arm64 llvm builds of ANGLE and Mesa once, each checked by its SHA-256, and names them in `custom.py` (`mingw_prefix`, `angle_libs`, `mesa_libs`). Deletes `bin/`, so an earlier build's files never reach this build's artifact. For Linux, installs Godot's own Linux SDK `godot-2026.05.x-1` for the profile's architecture (GCC 15.2 with a glibc 2.34 sysroot, from `godotengine/buildroot`, checked by its SHA-256) once, and SCons builds with its GCC (`import_env_vars`), so the Linux editor and templates start on any distribution with glibc 2.34 or newer, as the workflow's Ubuntu 22.04 builds did. On macOS, installs the Vulkan SDK `1.4.363.1` (for MoltenVK) once with LunarG's unattended installer (`install_vulkan_sdk_macos.sh`). For Android, extracts the Swappy frame pacing libraries `v2023.3.0.0` once (checked by their SHA-256) and copies them into `thirdparty/swappy-frame-pacing`, and deletes the native libraries an earlier build left in `platform/android/java/lib/libs`, which Gradle would otherwise pack. For iOS, extracts MoltenVK `vulkan-sdk-1.3.283.0-2` (the release the workflow downloads, checked by its SHA-256) once. For the Web, installs 7-Zip `26.06`'s console `7za` once (checked by its SHA-256) and puts it on the PATH of SCons, which packs the zips with it (`install_7z.sh`). Writes `custom.py` with those paths and an SCons cache, and for a `-mono` editor the builder cannot run, the SCons profile of the x86_64 editor `post_build.py` generates its glue with (Windows: MSVC's ANGLE; Linux: the x86_64 SDK). Each install runs under a lock in the build account's folder, so two builds of the project on one builder never install the same thing at once; a download is renamed into place only when whole (an llvm-mingw, arm64 ANGLE or Mesa, or Linux SDK one is then marked complete), and the D3D12 installer's version is recorded only after it finished. Tells Cerebro the build started (`cerebro-started`). |
| `.dsl/build_actions/post_build.py` | after SCons | Windows and Linux, for a `-mono` editor only: generates the C# glue with the editor this build made (`--headless --generate-mono-glue`), then builds the GodotSharp assemblies into `bin/GodotSharp` (`Building C# Assemblies`). This replaces the workflow's glue download from `cdn.blazium.app/monoglue`, so `mono_glue_build.yml` is no longer needed and the glue always matches the commit. DSL's builders are x86_64 and cannot run the Windows arm64 and Linux x86_32, arm64 and arm32 editors, so for those it first builds an x86_64 `.NET` editor with the build's own SCons command (Windows: with MSVC and without D3D12, as the glue does not depend on the renderer) to generate the glue with, and removes that editor's files from `bin/` after; the workflow likewise uses one glue for every architecture. A `-mono` template needs neither. On macOS it reruns the build's own SCons command for `arch=x86_64` (templates: also both arches of `template_debug`), joins each pair with `lipo` into a universal binary, does the .NET steps above with the universal editor, and packs `bin/Blazium.app`, `bin/Blazium_mono.app` or `bin/macos_template.app` from `misc/dist` (`Prepare Editor`, `Prepare Templates`). For Android it reruns the build's own SCons command for `arm32`, `x86_64` and `x86_32` (templates: also all four of `template_debug`), then runs Gradle: the templates give `android_debug.apk`, `android_release.apk` (`.NET`: `android_monoDebug.apk`, `android_monoRelease.apk`) and `android_source.zip` in `bin/`; the editor gives the Android, Meta Quest and Pico editors, one folder of `bin/` each (`generateGodotEditor`, `generateGodotHorizonOSEditor`, `generateGodotPicoOSEditor`), signed with your keystore when its secrets are set (`Decode the keystore`). For iOS it reruns the build's own SCons command for the device's `template_debug` and the `x86_64` simulator's two targets, puts the four libraries and MoltenVK into a copy of `misc/dist/ios_xcode` and zips it as `bin/<name>-<channel>.zip`, as the workflow does. For the Web it does nothing: SCons itself packs the editor or export template zip into `bin/`. |
| `.dsl/build_actions/pre_archive.py` | before DSL stores the artifact | macOS only. Signs the editor `.app` with your Developer ID and notarizes and staples it when those secrets are set, then zips it with `ditto` as `bin/Blazium_macos.universal.zip` (templates: `bin/<name>-<channel>.zip`) and removes the `.app` (`Install the Apple certificate`, `Package Editor`, `Package Templates`). Templates are never signed, as in the workflow. |
| `.dsl/build_actions/post_archive.py` | after DSL stored the artifact | Packs `bin/` (macOS: the zip alone; the Android editor: each of its three folders, as `android-editor-<channel>`, `-meta` and `-pico`) as `<name>-<channel>.tar.gz`, uploads it to your Space under `<windows, macos, linux, android, ios or web-editor>/<line>/<channel>[/template]/` (`do-spaces-action`), and tells Cerebro it completed, with the CDN URL and SHA-256 (`cerebro-completed`). |
| `.dsl/build_actions/on_end.py` | after the verdict | On a failed build, tells Cerebro it failed (`cerebro-failed`). |
| `.dsl/build_actions/blazium_ci.py` | imported by the five above | Settings (`CHANNEL`, `ENGINE_REFERENCE`), the profile-to-artifact-name table, and the Cerebro and Spaces calls. |

The scripts use Python's standard library only; DSL runs them on its pinned Python 3.14.

## Settings and secrets

- Edit `CHANNEL` (`nightly`, `prerelease` or `release`) and `ENGINE_REFERENCE` (`blazium-dev` or `blazium_4.8`) in
  `blazium_ci.py`. A branch builds one channel. To build production binaries, add `production=yes` to a profile's
  `args` and remove its three `debug_*` arguments, as the workflow does when `production` is set.
- Set these in the project's build action secrets. They are written to a file only the build can read, and
  their values are masked in the build log:
  - `DO_ACCESS_KEY`, `DO_SECRET_KEY`, `DO_SPACE_NAME`, `DO_SPACE_REGION`, `CDN_URL`: publish to your Space. Without
    them, the build's artifact stays in DSL only.
  - `CEREBRO_URL`, `BLAZIUM_AUTH`: notify Cerebro. Without them, Cerebro is not told. The run id Cerebro sees is
    the DSL build's id, so the configurations of one DSL build are one Cerebro run.

  - `BUILD_CERTIFICATE_BASE64`, `P12_PASSWORD`: sign the macOS editor. The first is your Developer ID Application
    certificate with its private key, exported as a `.p12` and base64-encoded, as in the workflow. The certificate
    goes into a keychain of the job's own, deleted when signing ends; `KEYCHAIN_PASSWORD` is no longer needed, as
    that keychain gets a random password. Without them, the editor is zipped unsigned.
  - `NOTARY_KEY_P8`, `NOTARY_KEY_ID`, `NOTARY_ISSUER_ID`: notarize the signed editor. These are an App Store Connect
    API key (Users and Access, Integrations, Team Keys, with the Developer role): the `.p8` file's text, its key id
    and the issuer id. They replace the workflow's `APPLE_ID`, `APP_SPECIFIC_PASSWORD` and `APPLE_TEAM_ID`, because
    `notarytool` takes an Apple ID password only on its command line, where other processes on the builder can read
    it, and takes an API key as a file. Without them, the signed editor is not notarized.

  - `GODOT_ANDROID_SIGN_KEYSTORE_BAS64`, `GODOT_ANDROID_KEYSTORE_ALIAS`, `GODOT_ANDROID_SIGN_PASSWORD`: sign the
    Android editors, with the workflow's names. The keystore is written to the job's work folder for Gradle and
    deleted when the editors are packed. Without them, the release editors are unsigned; the templates are never
    signed, as in the workflow.

  A group with only some of its keys set fails the build and names the missing ones; notary secrets without signing
  secrets fail it too, since Apple notarizes only a signed app.

## Notes

- The D3D12 SDK, ANGLE, Mesa and the SCons cache (20 GiB limit) live in the build account's `%LOCALAPPDATA%`.
  They stay between your organization's builds on that builder. A clean build starts them again.
- Windows arm64: llvm-mingw (559 MB) and the arm64 ANGLE and Mesa live there too. llvm-mingw is pinned to the
  release the workflow builds with, and ANGLE and Mesa to the workflow's; raise their pins (`LLVM_MINGW`,
  `ANGLE_ARM64_LLVM`, `MESA_ARM64_LLVM` in `pre_build.py`) with their SHA-256 to move. DSL's builders are x86_64,
  so the arm64 builds are checked by their PE headers, never run, as in the workflow.
- `custom.py` sets `BUILD_NAME=blazium`, which the workflow passed as an environment variable, so the version string
  reads `...blazium` rather than `...custom_build`.
- .NET: the C# projects target `net6.0` and build with the builder's .NET SDK (9 or newer), which fetches the
  `net6.0` reference packs from NuGet on the first build. NuGet's package cache lives in the build account's
  profile and stays between builds.
- Linux: Godot's Linux SDK and the SCons cache live in the build account's `~/.blazium`. A DSL Linux builder's own
  GCC links against its own glibc, which is newer than most players' distributions have, so the builds use the SDK
  Godot builds its official Linux releases with; the rest of Godot's build packages are the builder's. The SDK is
  pinned; raise `LINUX_SDK_RELEASE` and the SHA-256 of each architecture's SDK in `LINUX_SDKS` in `pre_build.py`
  together to move. x86_32, arm64 and arm32 build with the SDK of their architecture (about 0.5 GB each); DSL's
  builders are x86_64 and cannot run them, so those builds are checked by their ELF headers and glibc floor, never
  run, as in the workflow.
- macOS: the Vulkan SDK and the SCons cache live in the build account's `~/.blazium`. The SDK is pinned, where the
  workflow took LunarG's latest on each run, so a build is the same build tomorrow; raise `VULKAN_SDK_VERSION` in
  `pre_build.py` to move. A `-mono` macOS build needs the .NET SDK on the Mac, as on Windows.
- Android: DSL installs the SDK platform, build tools and NDK that `platform/android/java/app/config.gradle` names
  (today 34, 34.0.0 and 23.2.8568313) and JDK 17 on the builder, as the workflow's `setup-java` and `setup-android`
  did, and hands their paths to SCons and these scripts. Swappy and the SCons cache live in the build account's
  `%LOCALAPPDATA%\Blazium`. Swappy is pinned to `godotengine/godot-swappy` `v2023.3.0.0`; raise `SWAPPY_VERSION` and
  `SWAPPY_SHA256` in `pre_build.py` together to move. A `.NET` template needs no glue: the assemblies come with the
  editor.
- iOS: DSL builds on the newest Xcode it has, 27 or later, where the workflow pins Xcode 16.2, and hands its
  `DEVELOPER_DIR` to SCons and these scripts. The iOS build needs no Vulkan SDK: the export template carries the
  pinned MoltenVK, which lives with the SCons cache in the build account's `~/.blazium`; raise `MOLTENVK_RELEASE` and
  `MOLTENVK_SHA256` in `blazium_ci.py` together to move. The build's deliverable, and the one file its tarball
  holds, is the template zip.
- Web: DSL builds on a Windows builder with Emscripten `3.1.64`, the workflow's `EM_VERSION`, which DSL installs once
  per builder and puts on the build's PATH (`EMSDK`, `emcc`), as `setup-emsdk` did. DSL's builders have no 7-Zip,
  so `pre_build.py` installs it with the SCons cache in the build account's `%LOCALAPPDATA%\Blazium`. The web
  editor's Docker image stays with your workflow.

## Windows code signing

Windows signing is set on DSL, not in these scripts: DSL signs the built `.exe` files before it stores the artifact.
Either add an SSL.com eSigner signing profile with your credentials on the project's Code signing page (the ones the
workflow's eSigner step used) and pick it for the branch, or ask us to sign them with Dev Stream Labs' own EV
code-signing certificate.

## The x86 editors need one change in Blazium

MSVC 14.44 (Visual Studio 2022 17.14, as on DSL's Windows builders and GitHub's `windows-latest`) stops with
`fatal error C1001: Internal compiler error` compiling `thirdparty/astcenc/astcenc_weight_align.cpp` for `x86_32`
under the `/fp:strict` that `platform/windows/detect.py` sets. Only editor builds compile the ASTC encoder, so
without a change `win-x86-editor` and `win-x86-editor-mono` fail and the templates do not. `modules/astcenc/SCsub`
builds astcenc with MSVC's default `/fp:precise` for x86_32 under MSVC only, and changes nothing else.

## The web builds on Windows need three changes in Blazium

The workflow builds the web on Linux; DSL builds it on Windows, where three steps of `platform/web` fail as they
stand. None of the changes alters a build on Linux or macOS.

- The web editor's closure compiler step ran `node node_modules/.bin/google-closure-compiler`. On Linux and macOS
  that is a link to the package's `cli.js`; on Windows it is a shell script, and node stops with a `SyntaxError`.
  `platform/web/emscripten_helpers.py` runs `cli.js` itself.
- The web editor's link line, once `em++.bat` hands it to Python, is longer than the 8,191 characters `cmd.exe`
  accepts, so SCons stops with `The command line is too long`. `platform/web/detect.py` already passes the
  archiver's arguments in a response file; on Windows it now does the same for the link, with forward slashes in
  paths, as emcc reads a response file the way a POSIX shell does.
- The web editor's own closure pass reads `EMCC_CLOSURE_ARGS`, which emcc splits as a POSIX shell does, so on
  Windows the `--externs` path of `modules/webxr/native/webxr.externs.js` lost its backslashes and closure could
  not read it. `platform/web/SCsub` quotes each path with `shlex.quote`, which leaves a path with no special
  characters unchanged.
