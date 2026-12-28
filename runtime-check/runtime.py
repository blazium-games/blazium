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
    for name in (["windows-editor"] if WIN else ["linux-editor", "web-nothreads-template"]):
        a = next(x for x in artifacts if x["name"] == name)
        with open("artifact.zip","wb") as f:
            sp.run(["gh","api",api+"artifacts/"+str(a["id"])+"/zip"],stdout=f,check=True)
        digest = "sha256:" + hashlib.sha256(Path("artifact.zip").read_bytes()).hexdigest()
        assert a["digest"] == digest
        print(name,a["id"],digest)
        with zipfile.ZipFile("artifact.zip") as z:
            z.extractall(name)
    os.environ.pop("GH_TOKEN",None)
    import matrix
    matrix.fetch_project("justamcp")
    shutil.copytree("projects/justamcp","projects/justamcp_editor")
    import numpy, soundfile
    p=Path("audio")
    p.mkdir()
    soundfile.write(p/"silence.ogg",numpy.zeros(44100*8),44100,format="OGG",subtype="VORBIS")
    shutil.copyfile("minimal.gd",p/"main.gd")
    (p/"main.tscn").write_text('[gd_scene load_steps=2 format=3]\n[ext_resource type="Script" path="res://main.gd" id="1"]\n[node name="Probe" type="Node"]\nscript=ExtResource("1")\n')
    (p/"project.godot").write_text('config_version=5\n[application]\nrun/main_scene="res://main.tscn"\n[rendering]\nrenderer/rendering_method="gl_compatibility"\n')

if sys.argv[1]=="fetch":
    fetch()
    sys.exit()

import matrix
editor=next(Path("windows-editor" if WIN else "linux-editor").rglob("blazium.windows.editor.x86_64.exe" if WIN else "blazium.linuxbsd.editor.x86_64")).resolve()
editor.chmod(0o755)
matrix.RESULTS.mkdir()
report={}
def record(key,value):
    print(key,value,flush=True)
    report[key]=value
    Path("results/report.json").write_text(json.dumps(report,indent=2))

def game(*args,mode="idle",path="audio"):
    out=sp.run([editor,"--headless","--path",path,*args],env=dict(os.environ,MODE=mode),stdout=sp.PIPE,stderr=sp.STDOUT,timeout=100)
    log=out.stdout.decode(errors="replace")
    assert not out.returncode,log[-1500:]
    return log

record("version",sp.check_output([editor,"--version"]).decode().strip())
for name in ("justamcp","justamcp_editor"):
    result=matrix.run(name,editor)
    log=Path("results",name+".log").read_text(errors="replace")
    assert "Catalog test (fixture): blazium_editor_state" in log
    record(name,result)
    record(name+"_shutdown_setting","shutdown_adb_on_exit" in log)

log=game("--import")
record("import_shutdown_setting","shutdown_adb_on_exit" in log)
for i in range(3):
    for mode in ["idle","active","stop","drain"]:
        log=game("--verbose",mode=mode)
        expected="MODE "+mode+" playing "+("false" if mode=="idle" else "true")
        assert expected in log,log[-1200:]
        record(mode+str(i),[s for s in ["AudioStreamPlaybackOggVorbis:", "resources still in use","SCRIPT ERROR:","shutdown_adb_on_exit"] if s in log])

if not WIN:
    import webtest
    webtest.run(game,record)
assert all(report[n]=="pass" for n in ("justamcp","justamcp_editor"))
assert not any(v for k,v in report.items() if k.endswith("shutdown_setting") or isinstance(v,list))
