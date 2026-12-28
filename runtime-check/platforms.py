import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import urllib.request
import zipfile

WIN = os.name == "nt"
head = "7eb3088273c460065bad2fdf8d0f89598d71c0dd"
api = "repos/blazium-games/blazium/actions/"

def fetch():
    def gh(path):
        return sp.check_output(["gh", "api", api + path])
    run = "runs/52203389293"
    assert json.loads(gh(run))["head_sha"] == head
    artifacts = json.loads(gh(run+"/artifacts"))["artifacts"]
    for name in (["windows-editor","windows-template"] if WIN else ["linux-editor","linux-template-mono","web-nothreads-template"]):
        a = next(x for x in artifacts if x["name"] == name)
        with open("artifact.zip","wb") as f:
            sp.run(["gh","api",api+"artifacts/"+str(a["id"])+"/zip"],stdout=f,check=True)
        digest = "sha256:" + hashlib.sha256(Path("artifact.zip").read_bytes()).hexdigest()
        assert a["digest"] == digest
        print(name,a["id"],digest)
        with zipfile.ZipFile("artifact.zip") as z:
            z.extractall(name)

    if not WIN:
        repo="blazium-games/blazium"
        tag="v0.9.182"
        tpz="Blazium_v0.9.182_export_templates.tpz"
        assets=json.loads(sp.check_output(["gh","api","repos/"+repo+"/releases/tags/"+tag]))["assets"]
        expected=next(a["digest"] for a in assets if a["name"]==tpz)
        sp.run(["gh","release","download",tag,"-R",repo,"-p",tpz],check=True)
        with open(tpz,"rb") as f:
            assert expected=="sha256:"+hashlib.file_digest(f,"sha256").hexdigest()
        with zipfile.ZipFile(tpz) as z:
            for n in ["android_debug.apk","android_release.apk"]:
                file=next(x for x in z.namelist() if Path(x).name==n)
                Path(n).write_bytes(z.read(file))
    os.environ.pop("GH_TOKEN",None)
    import re
    for name,sha in pins.items():
        assert re.fullmatch("template_[a-z0-9_]+",name) and re.fullmatch("[0-9a-f]{40}",sha)
        url=f"https://codeload.github.com/blazium-games/{name}/zip/{sha}"
        with urllib.request.urlopen(url,timeout=90) as r,open("stock.zip","wb") as f:
            shutil.copyfileobj(r,f)
        with zipfile.ZipFile("stock.zip") as z:
            z.extractall("stock")
        Path("stock",name+"-"+sha).rename(Path("stock",name))

pins=json.loads(Path("stock.json").read_text())
if sys.argv[1]=="fetch":
    fetch()
    sys.exit()

import re,threading,http.server,functools
editor=next(Path("windows-editor" if WIN else "linux-editor").rglob("blazium.windows.editor.x86_64.exe" if WIN else "blazium.linuxbsd.editor.x86_64")).resolve()
template=next(Path("windows-template" if WIN else "linux-template-mono").rglob("blazium.windows.template_release.x86_64.exe" if WIN else "blazium.linuxbsd.template_release.x86_64.mono")).resolve()
editor.chmod(0o755)
results=Path("results").resolve()
results.mkdir()
summary={}
def record(name,ok):
    print(name,ok,flush=True)
    summary[name]=ok
    (results/"report.json").write_text(json.dumps(summary,indent=2))

def run(args):
    r=sp.run(args,stdout=sp.PIPE,stderr=sp.STDOUT,timeout=180)
    text=r.stdout.decode(errors="replace")
    return r.returncode,text

def export(p,out,platform,custom,opts):
    (p/"export_presets.cfg").write_text(f'''[preset.0]
name="Smoke"
platform="{platform}"
runnable=true
export_filter="all_resources"
[preset.0.options]
custom_template/release="{custom.as_posix()}"
{opts}
''')
    rc,txt=run([editor,"--headless","--path",p,"--export-release","Smoke",out])
    if rc or not out.exists():
        print([l[:130] for l in txt.splitlines() if "ERROR:" in l][:4])
    return rc==0 and out.is_file(),txt

def mobile(p,dest):
    apk=dest/"starter.apk"
    ok,txt=export(p,apk,"Android",Path("android_release.apk").resolve(),'custom_template/debug="'+Path("android_debug.apk").resolve().as_posix()+'"\npackage/unique_name="org.example.smoke"\npackage/signed=false\ngradle_build/use_gradle_build=false\narchitectures/arm64-v8a=true\narchitectures/x86_64=true\npermissions/internet=false')
    record("android_shutdown","shutdown_adb_on_exit" not in txt and "EditorSettings::get_singleton" not in txt)
    if ok:
        with zipfile.ZipFile(apk) as z:
            ok='AndroidManifest.xml' in z.namelist() and any(x.startswith('lib/x86_64/') for x in z.namelist()) and z.testzip() is None
    record("android_export",ok)

def web(p,dest):
    from playwright.sync_api import sync_playwright
    site=dest/"site"
    site.mkdir()
    z=max(Path("web-nothreads-template").rglob("*.zip"),key=lambda path:path.stat().st_size).resolve()
    ok,txt=export(p,site/"index.html","Web",z,"variant/thread_support=false\nhtml/export_icon=false")
    record("web_export",ok)
    if not ok:return
    handler=functools.partial(http.server.SimpleHTTPRequestHandler,directory=site)
    with http.server.ThreadingHTTPServer(("127.0.0.1",0),handler) as server,sync_playwright() as pw:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        b=pw.chromium.launch(executable_path=shutil.which("google-chrome"),args=["--enable-unsafe-swiftshader"])
        page=b.new_page(viewport={"width":1050,"height":700})
        logs=[]
        page.on("console",lambda m:logs.append(m.text))
        page.on("pageerror",lambda m:logs.append("Page error "+str(m)))
        page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
        page.wait_for_timeout(14000)
        page.screenshot(path=results/"web.png")
        (results/"web.txt").write_text("\n".join(logs))
        record("web_started",page.locator('canvas').first.is_visible() and not page.locator('#status').is_visible())
        record("web_clean",not any(re.search(r"TCP|JustAMCP|listen failed|SCRIPT ERROR:|Page error",l,re.I) for l in logs))
        b.close()
        server.shutdown()

for n in pins:
    p=Path("stock",n).resolve()
    project=p/"project.blazium"
    cfg=project.read_text(encoding="utf-8-sig")
    assert not re.search(r'crash_reporter/(app_id|build_id)="[^"]+',cfg)
    dest=Path("out",n).resolve()
    dest.mkdir(parents=True)
    rc,text=run([editor,"--headless","--path",p,"--import"])
    record(n+"_import",not rc)
    if not WIN and n=="template_2d_menus":
        mobile(p,dest)
        web(p,dest)
    game=dest/("play.exe" if WIN else "play")
    ok,txt=export(p,game,"Windows Desktop" if WIN else "Linux",template,'binary_format/architecture="x86_64"\napplication/modify_resources=false\ndebug/export_console_wrapper=0')
    record(n+"_export",ok)
    if not ok:continue
    game.chmod(0o755)
    rc,text=run([game,"--headless","--verbose","--quit-after","150","--fixed-fps","60"])
    failures=[l[:145] for l in text.splitlines() if re.search("AudioStreamPlaybackOggVorbis:|resources still in use|SCRIPT ERROR:|handle_crash",l)]
    if failures or rc:print(n,rc,failures[:5])
    record(n+"_exit",not rc and not failures and "Blazium Engine" in text)
assert all(summary.values())
