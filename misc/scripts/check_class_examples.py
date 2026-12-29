"""Parse Blazium reference snippets in a disposable project using the published editor.

Run from the repository root with the editor path as the only argument.
Statements need function scope. Supply only the scene variables and game callbacks
assumed by each fragment. Execute offline examples and record dependencies for the rest.
"""

import json
import os
import re
import subprocess
import sys
import tempfile
import textwrap
import xml.etree.ElementTree as ET
from pathlib import Path

MODULES = """
ai_context ai_controller analytics anticheat assettags autowork blazium_games clickertools
coldstorage crash_reporter crowdcontrol dddbrowser device_autorun discord_module dotcsv
dotenv dotini dragonbones enet_server games_enet_webrtc gif goap httpserver inter_dvd
ircclient json_module justaacp justamcp jwttool kickapi livewallpaper llama_cpp multiuser_editor
navimesh_export obfuscation obsclient portals rcon remote_control screensaver semanticsearch
sherpa_onnx socialexports socketio sqlite3 steam tiled_importer town_sdk trenchbroom twitchapi
warcry xbox_module yaml
""".split()
BLOCK = re.compile(r"\[(codeblock|gdscript|csharp|luau)\b([^\]]*)\](.*?)\[/\1\]", re.S)


def examples(root):
    for module in MODULES:
        for path in sorted((root / "modules" / module / "doc_classes").glob("*.xml")):
            index = 0
            for element in ET.parse(path).iter():
                for block in BLOCK.finditer(element.text or ""):
                    index += 1
                    text = textwrap.dedent(block[3].strip("\n")).strip()
                    yield path, index, block[1] + block[2], text


def wrap(name, text):
    text = text.expandtabs(4)
    base = name if name in ("AutoworkTest", "DiscordEmbeddedAppClient", "YoutubePlayablesClient") else "Node"
    if re.search(r"^(extends|class_name) ", text, re.M):
        return text
    decl = "extends " + base + "\n"
    context = {
        "TelemetryConsentDialog": {"consent_dialog": "TelemetryConsentDialog"},
        "AutoworkInputSender": {"sender": "AutoworkInputSender"},
        "AutoworkTest": dict.fromkeys("player obj child_node node node2d base".split(), "Variant"),
        "ENetPacketUtils": {"raw_byte_array": "PackedByteArray"},
        "ENetServer": {"peer_id": "int", "sender_peer_id": "int"},
        "HTTPRequestContext": {"ctx": "HTTPRequestContext"},
        "CrowdControl": {"req_id": "String"},
        "IRCClient": {"irc": "IRCClient"},
        "DecodedJWT": {"jwt_string": "String"},
        "RCONClient": {"client": "RCONClient"},
        "RCONServer": {"server": "RCONServer", "client_id": "int"},
        "RCONPacket": {"received_data": "PackedByteArray", "packet": "PackedByteArray"},
        "SocketIONamespace": {"chat_ns": "SocketIONamespace", "user_id": "int"},
        "YouTube": {"lives": "int"},
        "ENetServerPeer": {"peer": "ENetServerPeer"},
        "DiscordEmbeddedAppClient": {"media_url": "String"},
        "BlaziumGoapAgent": {"actor": "Node"},
        "Steam": {"TOOL_APP_ID": "int", "GAME_APP_ID": "int"},
        "YAML": {"text": "String"},
        "YAMLParseResult": {"path": "String"},
    }
    for var, kind in context.get(name, {}).items():
        if re.search(rf"\b{var}\b", text) and not re.search(rf"\bvar {var}\b", text):
            decl += f"var {var}: {kind}\n"
    helpers = {
        "Steam": ["load_mod(folder)", "_on_lobby_list_received(lobbies)"],
        "ENetServerPeer": ["is_valid(data) -> bool: return false"],
        "RCONServer": ["_on_client_auth(id)", "_handle_kick(id, args, request)", "_on_kick_command(id, args, request)"],
        "SocketIOClient": ["handle_message(data)", "process_admin(data)"],
        "SocketIONamespace": [
            "display_message(msg)",
            "display_profile(profile)",
            "load_image_as_bytes() -> PackedByteArray: return PackedByteArray()",
            "update_player_position(id, pos)",
        ],
    }
    for signature in helpers.get(name, []):
        method = signature.split("(")[0]
        if method in text and "func " + method not in text:
            decl += "func " + signature + ("" if ":" in signature else ": pass") + "\n"
    if name == "BlaziumGoapAgent":
        for kind in ("GatherWood", "BuildCampfire", "GoalSurvive"):
            decl += f'const {kind} = preload("res://{kind}.gd")\n'
    if name in ("RCONServer", "SocketIOClient") and text.startswith("#") and "\nfunc " in text:
        statements, functions = text.split("\nfunc ", 1)
        text = "func _ready():\n" + textwrap.indent(statements, "    ") + "\nfunc " + functions
    if name == "JustAMCPRuntime":
        # The singleton only exists when hosting is enabled. Type-check without starting a server.
        return (
            decl
            + "func example(runtime: JustAMCPRuntime):\n"
            + textwrap.indent(text.replace("JustAMCPRuntime.", "runtime."), "    ")
        )
    if text.startswith("var a = 0:"):
        member, text = text.split("\n\n", 1)
        decl += member + "\n"
    if re.search(r"^func ", text, re.M):
        return decl + text
    return decl + "func example():\n" + textwrap.indent(text, "    ")


def runtime(path, index, text):
    name = path.stem
    if name == "AutoworkTest":
        if re.match(
            r"assert_(almost_|between|not_between|dir_|file_|does_not_have|eq|has\(|ne\(|not_typeof|string_|typeof)",
            text,
        ):
            return "example"
        return "needs a test scene, spy, signal or test runner"
    if name in ("BlaziumGoapAction", "BlaziumGoapGoal"):
        return "construct"
    if name in ("Analytics", "YouTube"):
        return "_ready" if text.startswith("func _ready") else "example"
    if name in (
        "BlaziumBigNum",
        "BlaziumBugReportForm",
        "BlaziumGoapWorldState",
        "BlaziumGoapAgent",
        "YAML",
        "YAMLParseResult",
        "JWT",
        "JWTBuilder",
        "ENetPacketUtils",
        "RCONPacket",
        "TelemetryConsentDialog",
        "JustAMCPPrompt",
        "JustAMCPResource",
        "JustAMCPResourceExecutor",
        "JustAMCPPromptExecutor",
        "JustAMCPToolExecutor",
    ):
        return "example"
    return {
        "steam": "Steam client and app ID",
        "ircclient": "IRC server or scene node",
        "socketio": "Socket.IO server and game callbacks",
        "rcon": "connected client or listening server",
        "justamcp": "MCP server",
        "obsclient": "OBS Studio session",
        "socialexports": "embedded platform host",
        "yaml": "imported story resource",
        "autowork": "input replay target",
        "dragonbones": "armature and animation",
        "navimesh_export": "navigation scene",
        "crash_reporter": "saved freeze and confirmation UI",
        "blazium_games": "browser player and achievement",
        "enet_server": "live ENet session",
        "httpserver": "HTTP listener or request",
        "jwttool": "existing token",
        "kickapi": "Kick account",
        "twitchapi": "Twitch account",
        "crowdcontrol": "Crowd Control session",
    }.get(path.parts[-3], "no offline fixture defined")


SETUP = {
    "TelemetryConsentDialog": "consent_dialog = TelemetryConsentDialog.new(); add_child(consent_dialog)",
    "ENetPacketUtils": 'raw_byte_array = ENetPacketUtils.encode_auto({"type":"chat"})',
    "BlaziumGoapAgent": "actor = self",
    "YAMLParseResult": 'path = "res://save.yaml"',
    "YAML": 'text = "scene: intro"',
}


DRIVER = """
extends SceneTree

func _initialize():
    var save = FileAccess.open("user://save.yaml", FileAccess.WRITE)
    save.store_line("scene: intro")
    save.close()
    check.call_deferred()

func check():
    for id in FileAccess.get_file_as_string("res://ids").split("\\n", false):
        print("BEGIN ", id)
        var source = GDScript.new()
        source.source_code = FileAccess.get_file_as_string("res://" + id + ".txt")
        var status = source.reload()
        var method = FileAccess.get_file_as_string("res://" + id + ".mode")
        if status == OK and not method.is_empty():
            var instance = source.new()
            root.add_child(instance)
            if method == "example":
                instance.example()
            if instance is AutoworkTest and instance.get_fail_count() != 0:
                status = FAILED
            instance.free()
        print("END ", id, " ", status)
    quit()
"""


def main():
    out = Path("sample-report")
    out.mkdir(exist_ok=True)
    rows = []
    csharp = []
    ids = []
    with tempfile.TemporaryDirectory() as directory:
        project = Path(directory)
        (project / "project.godot").write_text("config_version=5\n")
        (project / "scripts").mkdir()
        (project / "scripts/player.gd").write_text("extends Node\n")
        (project / "save.yaml").write_text("scene: intro\n")
        (project / "driver.gd").write_text(DRIVER)
        for path, index, lang, text in examples(Path(".")):
            key = f"{path.stem}-{index}"
            row = dict(path=str(path), sample=key, language=lang, status="pending")
            rows.append(row)
            if lang == "codeblock lang=text":
                json.loads(text)
                row["status"] = "JSON"
            elif text.startswith("blazium --"):
                row.update(status="not run", reason="CLI needs the referenced navigation project")
            elif lang == "csharp":
                csharp.append(f"class Example{len(csharp)} {{ void Run() {{\n{text}\n}} }}\n")
                row.update(
                    status="C# syntax only", reason="Roslyn step checks syntax, binding requires GodotSharpEditor"
                )
            else:
                assert lang in ("gdscript", "codeblock")
                ids.append(key)
                mode = runtime(path, index, text)
                if mode not in ("construct", "example", "_ready"):
                    row["reason"] = mode
                    mode = ""
                (project / (key + ".mode")).write_text(mode)
                setup = SETUP.get(path.stem, "")
                if path.stem == "RCONPacket":
                    if "received_data" in text:
                        setup = (
                            'received_data = RCONPacket.create_source_command(1, "status")'
                            if "parse_source" in text
                            else 'received_data = RCONPacket.create_battleye_command(1, "players")'
                        )
                    elif "verify_battleye" in text:
                        setup = 'packet = RCONPacket.create_battleye_command(1, "players")'
                if setup and setup.split()[0] in text and "var " + setup.split()[0] not in text:
                    text = setup + "\n" + text
                script = wrap(path.stem, text) + "\n"
                if script.startswith("class_name "):
                    (project / (script.split()[1] + ".gd")).write_text(script)
                (project / (key + ".txt")).write_text(script, encoding="utf-8")
        if not csharp:
            raise ValueError("Expected C# samples in NavimeshExporter")
        (out / "Examples.cs").write_text("\n".join(csharp), encoding="utf-8")
        assert ids and len(ids) == len(set(ids))
        (project / "ids").write_text("\n".join(ids))
        home = project / "home"
        home.mkdir()
        env = {"PATH": os.environ["PATH"], "HOME": str(home), "LANG": "C.UTF-8"}
        proc = subprocess.run(
            [str(Path(sys.argv[1]).resolve()), "--headless", "--path", directory, "--script", "driver.gd"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=90,
            text=True,
            env=env,
        )
        (out / "editor.log").write_text(proc.stdout)
        if proc.returncode != 0 or "93d54add" not in proc.stdout:
            raise RuntimeError("Expected the published 0.9.198 editor. See editor.log")
        for row in rows:
            if row["status"] != "pending":
                continue
            key = row["sample"]
            _, begin, result = proc.stdout.partition("BEGIN " + key + "\n")
            if not begin or "END " + key + " " not in result:
                raise RuntimeError(f"Incomplete result for {key}. See editor.log")
            log, tail = result.split("END " + key + " ", 1)
            if tail.splitlines()[0] != "0" or "ERROR:" in log:
                row["status"] = "failed"
                row["reason"] = log.strip()
                print(key, log.strip()[:180])
            else:
                row["status"] = "parsed" if "reason" in row else "ran"
    (out / "samples.json").write_text(json.dumps(rows, indent=2))
    print(len(rows), "examples")
    return int(any(r["status"] == "failed" for r in rows))


if __name__ == "__main__":
    sys.exit(main())
