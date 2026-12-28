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
    for name in (["windows-editor","windows-template"] if WIN else ["linux-editor"]):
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
            for n in ["android_debug.apk","android_release.apk","android_source.zip"]:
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

pins={"template_2d_menus":json.loads(Path("stock.json").read_text())["template_2d_menus"]}
if sys.argv[1]=="fetch":
    fetch()
    sys.exit()

import re,threading,http.server,functools
editor=next(Path("windows-editor" if WIN else "linux-editor").rglob("blazium.windows.editor.x86_64.exe" if WIN else "blazium.linuxbsd.editor.x86_64")).resolve()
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
include_filter=""
exclude_filter=""
export_path=""
[preset.0.options]
custom_template/release="{custom.as_posix()}"
{opts}
''')
    rc,txt=run([editor,"--headless","--path",p,"--export-release","Smoke",out])
    if rc or not out.exists():
        print([l[:130] for l in txt.splitlines() if any(t in l.lower() for t in ("error","warning","template","sdk","compression","keystore","gradle"))][-12:])
    return rc==0 and out.is_file(),txt

def mobile(p,dest):
    apk=dest/"starter.apk"
    ok,txt=export(p,apk,"Android",Path("android_release.apk").resolve(),'custom_template/debug="'+Path("android_debug.apk").resolve().as_posix()+'"\npackage/unique_name="org.example.smoke"\npackage/signed=false\ngradle_build/use_gradle_build=false\narchitectures/arm64-v8a=true\narchitectures/x86_64=true\npermissions/internet=false')
    record("android_shutdown","shutdown_adb_on_exit" not in txt and "EditorSettings::get_singleton" not in txt)
    if ok:
        with zipfile.ZipFile(apk) as z:
            ok='AndroidManifest.xml' in z.namelist() and any(x.startswith('lib/x86_64/') for x in z.namelist()) and z.testzip() is None
    record("android_export",ok)


for name in ('_sc_','._sc_'):
    (editor.parent/name).touch()
p=Path('stock/template_2d_menus').resolve()
project=p/"project.blazium"
project.write_text(project.read_text().replace("[rendering]","[rendering]\\ntextures/vram_compression/import_etc2_astc=true".replace("\\n","\n")))
debug=Path("test-debug.keystore").resolve()
sp.run([Path(os.environ["JAVA_HOME_17_X64"])/"bin/keytool","-genkeypair","-alias","androiddebugkey","-keyalg","RSA","-keystore",debug,"-storepass","android","-keypass","android","-dname","CN=Android Debug","-validity","1"],check=True)
rc,txt=run([editor,'--headless' ,'--path',p,'--import'])
assert not rc
data=editor.parent/'editor_data'
settings=list(data.rglob('editor_settings*.tres'))
print([x.name for x in settings])
if not settings:
    data.mkdir(exist_ok=True)
    settings=[data/'editor_settings-4.8.tres']
    settings[0].write_text('[gd_resource type="EditorSettings" format=3]\n\n[resource]\n')
for file in settings:
    options={'debug_keystore':str(debug),'java_sdk_path':os.environ['JAVA_HOME_17_X64'],'android_sdk_path':os.environ['ANDROID_HOME']}
    old=file.read_text().splitlines()
    lines=[l for l in old if not any(l.startswith('export/android/'+k+' ') for k in options)]
    lines+=['export/android/'+k+' = '+json.dumps(v) for k,v in options.items()]
    file.write_text('\n'.join(lines)+'\n')
for i in range(2):
    d=Path('out'+str(i)).resolve()
    d.mkdir()
    mobile(p,d)
    record('exit'+str(i),summary['android_shutdown'] and summary['android_export'])
assert all(summary.values())
