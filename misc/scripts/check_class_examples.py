from pathlib import Path
import re
import textwrap
import xml.etree.ElementTree as ET
import json
import subprocess
import tempfile
import sys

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
        "SocketIONamespace": ["display_message(msg)", "display_profile(profile)", "load_image_as_bytes() -> PackedByteArray: return PackedByteArray()", "update_player_position(id, pos)"],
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
    if text.startswith("var a = 0:"):
        member, text = text.split("\n\n", 1)
        decl += member + "\n"
    if re.search(r"^func ", text, re.M):
        return decl + text
    return decl + "func example():\n" + textwrap.indent(text, "    ")


DRIVER = """
extends SceneTree

func _initialize():
    for id in FileAccess.get_file_as_string("res://ids").split("\\n", false):
        print("BEGIN ", id)
        var source = GDScript.new()
        source.source_code = FileAccess.get_file_as_string("res://" + id + ".txt")
        var status = source.reload()
        print("END ", id, " ", status)
    quit()
"""


def main():
    out = Path("sample-report")
    out.mkdir(exist_ok=True)
    rows = []
    ids = []
    with tempfile.TemporaryDirectory() as directory:
        project = Path(directory)
        (project / "project.godot").write_text("config_version=5\n")
        (project / "driver.gd").write_text(DRIVER)
        for path, index, lang, text in examples(Path(".")):
            key = f"{path.stem}-{index}"
            row = dict(path=str(path), sample=key, language=lang, status="pending")
            rows.append(row)
            if lang == "codeblock lang=text":
                json.loads(text)
                row["status"] = "JSON"
            elif text.startswith("blazium --"):
                row["status"] = "CLI"
            elif lang == "csharp":
                (out / "Example.cs").write_text("class Example { void Run() {\n" + text + "\n} }\n")
                row["status"] = "C#"
            else:
                assert lang in ("gdscript", "codeblock")
                ids.append(key)
                script = wrap(path.stem, text) + "\n"
                if script.startswith("class_name "):
                    (project / (script.split()[1] + ".gd")).write_text(script)
                (project / (key + ".txt")).write_text(script, encoding="utf-8")
        assert ids and len(ids) == len(set(ids))
        (project / "ids").write_text("\n".join(ids))
        proc = subprocess.run([str(Path(sys.argv[1]).resolve()), "--headless", "--path", directory, "--script", "driver.gd"],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90, text=True)
        (out / "editor.log").write_text(proc.stdout)
        assert proc.returncode == 0
        for row in rows:
            if row["status"] != "pending":
                continue
            key = row["sample"]
            result = proc.stdout.split("BEGIN " + key + "\n", 1)[1]
            log, tail = result.split("END " + key + " ", 1)
            if tail.splitlines()[0] != "0":
                row["status"] = "failed"
                row["reason"] = log.strip()
                print(key, log.strip()[:180])
            else:
                row["status"] = "parsed"
    (out / "samples.json").write_text(json.dumps(rows, indent=2))
    print(len(rows), "examples")
    return int(any(r["status"] == "failed" for r in rows))


if __name__ == "__main__":
    sys.exit(main())
