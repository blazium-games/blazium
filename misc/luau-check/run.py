from pathlib import Path
from playwright.sync_api import sync_playwright
import http.server, threading, subprocess, sys, os, shutil, tempfile, json

root = Path(__file__).parent.resolve()
editor, win, web, out = map(lambda arg: Path(arg).resolve(), sys.argv[1:5])
control = "--old-control" in sys.argv
failures = []
out.mkdir(parents=True, exist_ok=True)

def run(cmd, log, env, wd, timeout=120):
    p = subprocess.run(cmd, cwd=wd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, timeout=timeout)
    text = p.stdout.decode("utf-8", errors="replace").replace(str(wd), "<scratch>")
    log.write_text(text, encoding="utf-8")
    print(log.name, p.returncode, flush=True)
    if p.returncode or "SCRIPT ERROR:" in text:
        raise RuntimeError(text[-1500:])
    return text

def browser(folder, evidence):
    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self,*args,**kwargs):
            super().__init__(*args, directory=str(folder),**kwargs)
        def end_headers(self):
            self.send_header("Cross-Origin-Opener-Policy","same-origin")
            self.send_header("Cross-Origin-Embedder-Policy","require-corp")
            super().end_headers()
    lines = []
    with http.server.ThreadingHTTPServer(("127.0.0.1",0),Handler) as server, sync_playwright() as pw:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        url = "http://127.0.0.1:%d/" % server.server_port
        b = pw.chromium.launch(channel="msedge",headless=True,args=["--disable-background-networking","--enable-unsafe-swiftshader","--use-angle=swiftshader"])
        page = b.new_page(viewport={"width":900,"height":640}, service_workers="block")
        page.route("**/*",lambda r: r.continue_() if r.request.url.startswith(url) else r.abort())
        page.on("console",lambda m: lines.append(m.text))
        page.on("pageerror",lambda e: lines.append("ERROR: "+str(e)))
        try:
            page.goto(url)
            for _ in range(300):
                if any("RESULT " in s for s in lines):break
                page.wait_for_timeout(200)
            page.wait_for_timeout(800)
        finally:
            page.screenshot(path=str(evidence/"web.png"))
            (evidence/"web.log").write_text("\n".join(lines), encoding="utf-8")
            b.close()
            server.shutdown()
    return "\n".join(lines)

def check(text, enabled):
    n = 17 if enabled else 9
    result = f"RESULT PASS {n}/{n} enabled={str(enabled).lower()}"
    if "ERROR:" in text or "FAIL  " in text or text.count(result)!=1 or text.count("PASS  ")!=n:
        raise AssertionError(text[-1400:])
    return result

def trial(enabled):
    dest = out/("enabled" if enabled else "defaults")
    dest.mkdir()
    with tempfile.TemporaryDirectory(prefix="parent-check-") as tmp:
        wd = Path(tmp)
        project = wd/"project"
        shutil.copytree(root/"project",project)
        cfg = project/"project.godot"
        if not enabled:
            cfg.write_text(cfg.read_text().replace("classes/inherit_parent_methods=true","").replace("runtime/stop_on_invalid_calls=true",""))
        env = {**os.environ,"APPDATA":tmp,"LOCALAPPDATA":tmp,"HOME":tmp,"USERPROFILE":tmp}
        for k in ("GH_TOKEN","GITHUB_TOKEN","ACTIONS_RUNTIME_TOKEN"):
            env.pop(k,None)
        winout = wd/"win"
        www = wd/"web"
        winout.mkdir()
        www.mkdir()
        exe = winout/"fixture.exe"
        (project/"export_presets.cfg").write_text(f"""[preset.0]
name="Windows Desktop"
platform="Windows Desktop"
runnable=true
export_filter="all_resources"
include_filter="*.luau"
exclude_filter=""
export_path=""
[preset.0.options]
custom_template/release="{win.as_posix()}"
binary_format/architecture="x86_64"
binary_format/embed_pck=false
application/modify_resources=false
[preset.1]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter="*.luau"
exclude_filter=""
export_path=""
[preset.1.options]
custom_template/release="{web.as_posix()}"
variant/extensions_support=false
variant/thread_support=false
html/experimental_virtual_keyboard=false
""")
        if control:
            presets = project/"export_presets.cfg"
            presets.write_text(presets.read_text().replace("runnable=true","runnable=true\nscript_export_mode=0"))
        base=[editor,"--headless","--path",project]
        run(base+["--import"], dest/"import.log",env,wd)
        try:
            print("Editor",check(run(base,dest/"editor.log",env,wd,45),enabled),flush=True)
        except Exception as exc:
            print("Editor failed",repr(exc),flush=True)
            failures.append((enabled,"Editor"))
        for label,preset,target in [("win","Windows Desktop",exe),("web","Web",www/"index.html")]:
            try:
                run(base+["--export-release",preset,target],dest/(label+"-export.log"),env,wd)
                assert target.is_file() and target.stat().st_size>0
                if label=="win":
                    log=dest/"windows.log"
                    run([exe,"--headless","--log-file",log],dest/"windows-console.log",env,winout,45)
                    text=log.read_text(encoding="utf-8")
                else:
                    text=browser(www,dest)
                print(label,check(text,enabled),flush=True)
            except Exception as exc:
                print(label,"failed",repr(exc),flush=True)
                failures.append((enabled,label))

if __name__=="__main__":
    trial(False)
    if not control: trial(True)
    if failures: raise SystemExit(str(failures))
