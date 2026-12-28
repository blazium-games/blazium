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
head = "2dd2bcf60fb87fca124e9eba51fd88314148c79d"
api = "repos/blazium-games/blazium/actions/"

def fetch():
    def gh(path):
        return sp.check_output(["gh", "api", api + path])
    run = "runs/52215762053"
    assert json.loads(gh(run))["head_sha"] == head
    artifacts = json.loads(gh(run+"/artifacts"))["artifacts"]
    for name in (["windows-editor"] if WIN else ["linux-editor"]):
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


import time,re
record("version",sp.check_output([editor,"--version"]).decode().strip())
for name in ("justamcp","justamcp_editor"):
    t=time.monotonic()
    result=matrix.run(name,editor)
    log=Path("results",name+".log").read_text(encoding="utf8",errors="replace")
    clean,n=matrix._EXPECTED_PARSE.subn("",log)
    calls=re.findall(r"Catalog test \(\w+\): (blazium_\w+)",log)
    record(name, result)
    record(name+"_seconds",round(time.monotonic()-t,2))
    record(name+"_expected_parse",n)
    record(name+"_last",calls[-1:] or [])
    record(name+"_catalog",all("blazium_"+tool in calls for tool in ("editor_state","debug_run","debug_stop","autowork_is_running")))
    record(name+"_shutdown_setting","shutdown_adb_on_exit" in log)
    record(name+"_counts",re.findall(r"(?:Failing Asserts|Tests Run):\s*(\d+|None!)",log))
    record(name+"_other_script_errors",clean.count("SCRIPT ERROR:"))
    record(name+"_diagnostics",re.findall(r"^SCRIPT ERROR: ([A-Za-z ]{1,42}):",clean,re.M)[:15])
assert all(report[n]=="pass" and report[n+"_catalog"] and not report[n+"_shutdown_setting"] for n in ("justamcp","justamcp_editor"))
