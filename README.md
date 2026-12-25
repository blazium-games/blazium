# Blazium Engine

<p align="center">
  <a href="https://blazium.app">
    <img src="misc/readme/banner.png" width="100%" alt="Blazium Engine, the Godot 4.8 line: the editor and a module test run">
  </a>
</p>

<p align="center">
  <a href="https://blazium.app/download">Download</a> ·
  <a href="https://docs.blazium.app">Docs</a> ·
  <a href="https://blazium.app/features">Features</a> ·
  <a href="#built-in-modules-each-with-its-own-tests">Modules</a> ·
  <a href="https://blazium.app/news">News</a> ·
  <a href="https://blazium.app/chat">Discord</a>
</p>

## 2D and 3D cross-platform game engine

**[Blazium Engine](https://blazium.app) is a free, open-source game engine for 2D and 3D games and applications.** It is built on the [Godot Engine](https://godotengine.org), with the first commit in [October 2024](https://github.com/blazium-games/blazium/commit/e86a91030a60be7d37e99c7a6069d75181d5138c). It is released under the [MIT license](https://mit-license.org). There is no royalty, no seat fee, and no revenue threshold. A game made with Blazium, including the engine code shipped with it, can be used under that license.

There are two engine lines. They are not interchangeable. A project opened on one line is not the same project as on the other.

**You are on `blazium_4.8`, the Godot 4.8 line.** `version.py` is Godot 4.8.0, status `dev`, and the product version is `0.9.0-dev`; releases from this line are numbered 0.9.x. The newest one tested here is 0.9.83, built on 2026-12-19, which reports `0.9.83.release (4.8.dev.blazium)`. Hub, the crash reporter, and the skills and subagents track this line. The skills API baseline 0.8.x applies here, not on `blazium-dev`.

[`blazium-dev`](https://github.com/blazium-games/blazium/tree/blazium-dev) is the Godot 4.3 line, released as 0.6.x, for projects that stay on the Godot 4.3 base. It does not have the AI, Anticheat, ColdStorage or Warcry modules.

The last published release write-up is [0.6.725](https://blazium.app/changelog?v=release_0.6.725) (2026-07-01). Download current builds from the [download page](https://blazium.app/download), or with the [Blazium CLI](https://blazium.app/download/cli): `blazium-cli install 0.9.83`.

## What Blazium adds

On top of the Godot editor it is based on, Blazium ships first-party modules and editor tools. Grouped below; the [0.6.725 notes](https://blazium.app/changelog?v=release_0.6.725) cover the earlier ones in detail, and the module table further down lists everything in this branch:

- **Editor and agents:** an MCP server in the editor (JustAMCP), the Autowork testing framework, and real-time multiuser editing.
- **Stores and platforms:** a first-party Steam module, the Discord Social SDK, and Microsoft GDK export.
- **Data:** CSV, ENV, and INI, SQLite, JWT, and arbitrary-precision numbers.
- **Content and gameplay:** a Tiled importer, goal-oriented action planning (GOAP), and experimental Luau.
- **Live operations:** Twitch, Kick, OBS, IRC, RCON, Socket.IO, and an HTTP server.
- **AI in games:** AI Context builds token-budgeted prompts from game state, AI Controller lets an AI player act through declared actions, and llama.cpp and sherpa-onnx run language and speech models on the player's machine.
- **Security and teams:** Anticheat runtimes with an ops channel, build watermarking (Obfuscation), ColdStorage version control in the editor, and Warcry voice chat.
- **Export targets:** Interactive DVD, Windows screensaver, live wallpaper and disc autorun, plus visionOS (`platform/visionos`). N64, PS1 and PS2 export live on the `feat/console-exports` branch and are built with the [Blazium Toolchain](https://blazium.app/download/toolchain). `ps3` and `ps4` are reserved and do not ship.

## Built-in modules, each with its own tests

This branch has 51 first-party modules. Each one has a separate test project on GitHub that runs headless with the engine's own Autowork framework, so you can check a module on a real build. [`blazium-cli`](https://blazium.app/download/cli) downloads an editor by version number and prints its path:

```bash
blazium-cli install 0.9.83
"$(blazium-cli editors path 0.9.83)" --headless --path <module>_module_tests -s run_tests.gd
```

Modules that register editor-only classes need `--editor` as well: Agent Client Protocol, Anticheat, Asset Tags, ColdStorage, JSON files, Multi-user editor, Navmesh Export, Obfuscation, Semantic Search, TrenchBroom, Warcry voice. Each test project's README says so.

| Group | Modules (linked to their test projects) |
|---|---|
| Editor and AI agents | [Agent Client Protocol](https://github.com/blazium-games/justaacp_module_tests), [Asset Tags](https://github.com/blazium-games/assettags_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-assettags-walkthrough.mp4)), [ColdStorage](https://github.com/blazium-games/coldstorage_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-coldstorage-walkthrough.mp4)), [MCP server](https://github.com/blazium-games/justamcp_module_tests), [Multi-user editor](https://github.com/blazium-games/multiuser_editor_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-multiuser-editor-walkthrough.mp4)), [Remote Control](https://github.com/blazium-games/remote_control_module_tests), [Semantic Search](https://github.com/blazium-games/semanticsearch_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-semanticsearch-walkthrough.mp4)) |
| AI in games | [AI Context](https://github.com/blazium-games/ai_context_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-ai-context-walkthrough.mp4)), [AI Controller](https://github.com/blazium-games/ai_controller_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-ai-controller-walkthrough.mp4)), [GOAP](https://github.com/blazium-games/goap_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-goap-walkthrough.mp4)), [llama.cpp](https://github.com/blazium-games/llama_cpp_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-llama-cpp-walkthrough.mp4)), [Sherpa-ONNX speech](https://github.com/blazium-games/sherpa_onnx_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-sherpa-onnx-walkthrough.mp4)) |
| Data and files | [CSV](https://github.com/blazium-games/dotcsv_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-dotcsv-walkthrough.mp4)), [DotENV](https://github.com/blazium-games/dotenv_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-dotenv-walkthrough.mp4)), [INI files](https://github.com/blazium-games/dotini_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-dotini-walkthrough.mp4)), [JSON files](https://github.com/blazium-games/json_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-json-walkthrough.mp4)), [SQLite](https://github.com/blazium-games/sqlite3_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-sqlite3-walkthrough.mp4)) |
| Networking and servers | [ENet over WebRTC](https://github.com/blazium-games/games_enet_webrtc_module_tests), [ENet Server](https://github.com/blazium-games/enetserver_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-enetserver-walkthrough.mp4)), [HTTP Server](https://github.com/blazium-games/httpserver_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-httpserver-walkthrough.mp4)), [OpenSSL TLS](https://github.com/blazium-games/openssl_tls_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-openssl-tls-walkthrough.mp4)), [RCON](https://github.com/blazium-games/rcon_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-rcon-walkthrough.mp4)), [Socket.IO Client](https://github.com/blazium-games/socketio_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-socketio-walkthrough.mp4)), [Warcry voice](https://github.com/blazium-games/warcry_module_tests) |
| Streaming and live ops | [Crowd Control](https://github.com/blazium-games/crowdcontrol_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-crowdcontrol-walkthrough.mp4)), [IRC Client](https://github.com/blazium-games/irc_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-irc-walkthrough.mp4)), [Kick API](https://github.com/blazium-games/kickapi_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-kickapi-walkthrough.mp4)), [OBS Client](https://github.com/blazium-games/obsclient_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-obsclient-walkthrough.mp4)), [Twitch API](https://github.com/blazium-games/twitchapi_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-twitchapi-walkthrough.mp4)) |
| Stores, platforms and identity | [Blazium Games SDK](https://github.com/blazium-games/blazium_games_module_tests), [Discord Social SDK](https://github.com/blazium-games/discord_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-discord-walkthrough.mp4)), [JWT](https://github.com/blazium-games/jwttool_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-jwttool-walkthrough.mp4)), [Microsoft GDK](https://github.com/blazium-games/xbox_module_tests), [Social exports](https://github.com/blazium-games/socialexports_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-socialexports-walkthrough.mp4)), [Steamworks](https://github.com/blazium-games/steam_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-steam-walkthrough.mp4)), [Web portals](https://github.com/blazium-games/portals_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-portals-walkthrough.mp4)) |
| Content and gameplay | [BigNum](https://github.com/blazium-games/clickertools_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-clickertools-walkthrough.mp4)), [GIF](https://github.com/blazium-games/gif_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-gif-walkthrough.mp4)), [Luau](https://github.com/blazium-games/luau_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-luau-walkthrough.mp4)), [Navmesh Export](https://github.com/blazium-games/navimesh_export_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-navimesh-export-walkthrough.mp4)), [Tiled Importer](https://github.com/blazium-games/tiled_importer_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-tiled-importer-walkthrough.mp4)), [TrenchBroom](https://github.com/blazium-games/trenchbroom_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-trenchbroom-walkthrough.mp4)) |
| Export targets | [Device Autorun](https://github.com/blazium-games/device_autorun_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-device-autorun-walkthrough.mp4)), [Interactive DVD](https://github.com/blazium-games/inter_dvd_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-inter-dvd-walkthrough.mp4)), [Live Wallpaper](https://github.com/blazium-games/livewallpaper_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-livewallpaper-walkthrough.mp4)), [Screensaver](https://github.com/blazium-games/screensaver_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-screensaver-walkthrough.mp4)) |
| Quality, safety and telemetry | [Analytics](https://github.com/blazium-games/analytics_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-analytics-walkthrough.mp4)), [Anticheat](https://github.com/blazium-games/anticheat_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-anticheat-walkthrough.mp4)), [Autowork](https://github.com/blazium-games/autowork_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-autowork-walkthrough.mp4)), [Crash Reporter](https://github.com/blazium-games/crash_reporter_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-crash-reporter-walkthrough.mp4)), [Obfuscation](https://github.com/blazium-games/obfuscation_module_tests) ([video](https://github.com/blazium-games/blazium-assets/blob/main/Marketing/Videos/modules/module-obfuscation-walkthrough.mp4)) |

On the released 0.9.83 editor for Windows, 44 of these 51 pass every test; the **video** links are recordings of those runs. The rest, and why, are listed in the [video catalog](https://github.com/blazium-games/blazium-assets/tree/main/Marketing/Videos), which has a walkthrough for every module. Some modules are off by default and need a build flag, for example `module_xbox_module_enabled=yes` for the Microsoft GDK and `module_games_enet_webrtc_enabled=yes` for ENet over WebRTC.

## Godot, Redot, and Blazium

Godot, Redot, and Blazium are MIT engines in the Godot family.

[Godot](https://godotengine.org) is the upstream project. [Redot](https://github.com/Redot-Engine/redot-engine/blob/master/README.md) was forked in September 2024. Its current line is the 26.x LTS, based on Godot 4.5. It stays close to upstream and adds selected language and editor features, including GDScript structs, traits, and nullable static types in the 26.3 beta.

Blazium’s difference inside that family is the modules above, plus the desktop and agent toolchain, and bridges to stores and consoles. This page does not claim that Redot lacks a feature that was not checked, and it does not claim that Blazium has Redot’s 26.3 language features.

## Unity, Unreal, and Blazium

Unity, Unreal, and Blazium are different engines. They are not forks of each other. The comparison here is license and workflow. It is not a claim of market share, and it is not a claim that Blazium matches Nanite, Lumen, or Unity’s mobile reach.

- **Unity** (Unity Technologies) is a C# editor. The editor is closed. Use is by seat subscription. The runtime fee was canceled on 12 September 2024 and does not apply to Unity 6 or earlier. Distributing the runtime has no royalty when the seat terms are met ([pricing update](https://unity.com/products/pricing-updates), [editor terms](https://unity.com/legal/editor-terms-of-service/software)). Source access is a paid plan feature, and modifications stay inside Unity’s license. Unity does not give you an MIT engine you can fork and ship.
- **Unreal** (Epic) uses C++ and Blueprints. Source is available under the EULA, and Epic keeps the engine IP. Games pay a 5% royalty on worldwide gross revenue after $1 million lifetime per product. Revenue from the Epic Games Store is royalty-free. Non-game commercial use over that revenue line is a seat license of $1,850 per seat per year ([license](https://www.unrealengine.com/license)).
- **Blazium** is MIT. No royalty, no seat fee, no revenue threshold. Scripting is GDScript first, with C# through the Mono module, C++ modules, and experimental Luau. The practical difference from Unity and Unreal is that license plus the first-party modules, Hub, CLI, toolchain, and agent skills.

## Blazium Engine

[Blazium Engine](https://blazium.app) is the free MIT game engine. The editor and the tools in the table below belong to it. `blazium-cli` installs editors, manages projects, remote-controls a running editor, and deploys to Steam and itch.io. Two lines ship: `blazium-dev` is the Godot 4.3+ line, and `blazium_4.8` is the Godot 4.8+ line. Hub, the crash reporter, skills, and subagents track `blazium_4.8`.

## Blazium Games

[Blazium Games](https://blazium.games) is a separate store, operated by Divine Games, Inc. It is the platform for playing and publishing games, applications, mods, and assets. A game on that store does not have to be made with the Blazium engine, and the engine does not require that store. `chauffeur` is the only upload tool for Blazium Games. Docs are at [docs.blazium.games](https://docs.blazium.games).

The Godot and Blazium editor AssetLib can list packages from `https://api.blazium.online/api/v1/public/asset-library`. The store has a Made with Blazium shelf. Those are the bridges. They do not make the engine and the store the same product.

## Community

- Official website: [https://blazium.app/](https://blazium.app/)
- IndieDB blog: [https://www.indiedb.com/engines/blazium-engine](https://www.indiedb.com/engines/blazium-engine)
- Official community: [Discord](https://blazium.app/chat)
- Docs: [docs.blazium.app](https://docs.blazium.app)

## Ecosystem

| Product | Role | Release |
|---------|------|---------|
| [Engine](https://github.com/blazium-games/blazium) | The editor. Two lines: `blazium-dev` (Godot 4.3+) and `blazium_4.8` (Godot 4.8+). Hub, crash reporter, skills, and subagents track `blazium_4.8`. | [blazium.app/download](https://blazium.app/download) |
| [CLI](https://github.com/blazium-games/blazium-cli) | Install editors, projects, remote control, Steam and itch.io deploy. Not the Games uploader. | Linux and Windows, x86_64 and x86_32. Catalog: [cli.json](https://cdn.blazium.app/cli/cli.json) |
| [Hub](https://github.com/blazium-games/blazium-hub) | Desktop companion; installers bundle the CLI. Engine builds track `blazium_4.8`. | Linux and Windows, x86_64 and x86_32. |
| [Crash reporter](https://github.com/blazium-games/blazium_crash_reporter) | Sidecar UI for engine and Hub crash reports. Engine builds track `blazium_4.8`. | Linux and Windows, x86_64 and x86_32. Catalog: [crash_reporter.json](https://cdn.blazium.app/crash_reporter/crash_reporter.json) |
| [Toolchain](https://github.com/blazium-games/blazium-toolchain) | PS1, PS2, N64, and Interactive DVD. `ps3` and `ps4` are reserved and do not ship. | Linux and Windows, x86_64 and x86_32. Catalog: [toolchain.json](https://cdn.blazium.app/toolchain/toolchain.json) |
| [Skills](https://github.com/blazium-games/blazium-skills) | Agent skill packs for Claude, Cursor, Codex, and Grok. Own semver, separate from the 0.8.x API baseline. | Catalog: [skills.json](https://cdn.blazium.app/skills/skills.json) |
| [Subagents](https://github.com/blazium-games/blazium-subagents) | Studio roster that loads those skills. Own semver. | Catalog: [subagents.json](https://cdn.blazium.app/subagents/subagents.json) |
| [Blazium Games](https://blazium.games) | Separate store. Upload with chauffeur, not with these tools. | Site [blazium.games](https://blazium.games), docs [docs.blazium.games](https://docs.blazium.games). |

## Getting the engine

Official binaries are on the [download page](https://blazium.app/download).

[Compilation instructions](https://docs.blazium.app/contributing/development/compiling) cover every supported platform.

To contribute, or to report a bug, start with the [contributing guide](CONTRIBUTING.md). The [class reference](https://docs.blazium.app/classes/index.html) is also available inside the editor. Docs are maintained in [blazium-docs](https://github.com/blazium-games/blazium-docs).

![Alt](https://repobeats.axiom.co/api/embed/1b819dee6b40c3805707313803df99f2ad12cb37.svg "Repobeats analytics image")
[![DigitalOcean Referral Badge](https://web-platforms.sfo2.cdn.digitaloceanspaces.com/WWW/Badge%201.svg)](https://www.digitalocean.com/?refcode=c9796b8f52e2&utm_campaign=Referral_Invite&utm_medium=Referral_Program&utm_source=badge)
