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
    shutil.copytree("projects/justamcp","projects/after_debug_stop")
    p=Path("projects/after_debug_stop/tests/test_catalog_sweep.gd")
    text=p.read_text()
    marker='\t\tvar input_schema: Dictionary = schema.get("inputSchema", {})'
    assert text.count(marker)==1
    text=text.replace(marker,'\t\tif tool_name == "blazium_debug_stop":\n\t\t\tprint("DIAGNOSTIC ONLY: stop omitted from second copy")\n\t\t\tcontinue\n'+marker)
    p.write_text(text)

if sys.argv[1]=="fetch":
    fetch()
    sys.exit()

import matrix
editor=next(Path("linux-editor").rglob("blazium.linuxbsd.editor.x86_64")).resolve()
editor.chmod(0o755)
matrix.RESULTS.mkdir()
report={}
for name in ("justamcp","after_debug_stop"):
    result=matrix.run(name,editor)
    log=Path("results",name+".log").read_text(errors="replace")
    report[name]={"state":result,"calls":[line[:115] for line in log.splitlines() if line.startswith("Catalog test (")][-6:],"last_tests":[line[:110] for line in log.splitlines() if line.startswith("=== Script:")][-4:]}
    print(report[name])
    Path("results/report.json").write_text(json.dumps(report,indent=2))
assert report["justamcp"]["state"]=="pass"
