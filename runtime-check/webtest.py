import functools
import http.server
import shutil
import threading
from pathlib import Path
from playwright.sync_api import sync_playwright


def run(game, record):
    packages=list(Path("web-nothreads-template").rglob("*.zip"))
    assert packages, list(Path("web-nothreads-template").rglob("*"))[:12]
    template=max(packages,key=lambda p:p.stat().st_size).resolve()
    root=Path("browser")
    root.mkdir()
    dest=Path("site").resolve()
    dest.mkdir()
    shutil.copy("audio/main.tscn",root/"main.tscn")
    (root/"main.gd").write_text('''extends Node
func _ready():
    var label = Label.new()
    label.text = "Blazium web runtime"
    label.position = Vector2(55, 70)
    label.add_theme_font_size_override("font_size", 38)
    add_child(label)
    await get_tree().create_timer(2.0).timeout
    print("WEB_RUNTIME_READY")
''')
    (root/"project.godot").write_text(Path("audio/project.godot").read_text()+'''
[blazium]
justamcp/game_control_enabled=true
''')
    (root/"export_presets.cfg").write_text(f'''[preset.0]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
[preset.0.options]
custom_template/release="{template}"
variant/extensions_support=false
variant/thread_support=false
''')
    game("--import",path=str(root))
    game("--export-release","Web",str(dest/"index.html"),path=str(root))
    handler=functools.partial(http.server.SimpleHTTPRequestHandler,directory=dest)
    with http.server.ThreadingHTTPServer(("127.0.0.1",0),handler) as server, sync_playwright() as pw:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        browser=pw.chromium.launch(executable_path=shutil.which("google-chrome"),args=["--enable-unsafe-swiftshader"])
        page=browser.new_page()
        messages=[]
        page.on("console",lambda m:messages.append(m.text))
        page.on("pageerror",lambda m:messages.append(str(m)))
        page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
        for i in range(60):
            if any("WEB_RUNTIME_READY" in m for m in messages):
                break
            page.wait_for_timeout(500)
        page.screenshot(path="results/web.png")
        Path("results/web.txt").write_text("\n".join(messages))
        browser.close()
        server.shutdown()
        record("web_ready",any("WEB_RUNTIME_READY" in m for m in messages))
        problems=[m for m in messages if any(x in m.lower() for x in ["tcp", "mcp", "listen failed","script error:"])]
        record("web_listener_errors",problems)
        assert not problems and any("WEB_RUNTIME_READY" in m for m in messages)
