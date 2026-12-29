from pathlib import Path
import hashlib, json, os, subprocess, zipfile, shutil

head = "bc12029b7f07a18cee2bfb91ba0cd62685777575"
run = 52503007853
assert os.environ["GITHUB_REPOSITORY"] == "blazium-games/blazium"
def api(path):
    return json.loads(subprocess.check_output(["gh", "api", "repos/blazium-games/blazium/actions/"+path]))

build = api("runs/"+str(run))
assert (build["head_sha"],build["head_branch"],build["event"],build["conclusion"]) == (head,"blazium_4.8","push","success")
pins = json.loads(Path("pins.json").read_text())
files = {
 "windows-editor": ("blazium.windows.editor.x86_64.exe","editor.exe"),
 "windows-template": ("blazium.windows.template_release.x86_64.exe","windows.exe"),
 "web-nothreads-template": ("blazium.web.template_release.wasm32.nothreads.zip","web.zip"),
}
assert set(pins)==set(files)
for name,(member,target) in files.items():
    item = pins[name]
    path = "artifacts/"+str(item["id"])
    asset = api(path)
    assert not asset["expired"] and asset["name"]==name and asset["workflow_run"]["id"]==run
    assert asset["digest"]==item["digest"]
    archive = Path(name+".zip")
    with archive.open("xb") as sink:
        subprocess.run(["gh","api","repos/blazium-games/blazium/actions/"+path+"/zip"],stdout=sink,check=True)
    with archive.open("rb") as source:
        assert "sha256:"+hashlib.file_digest(source,"sha256").hexdigest()==item["digest"]
    with zipfile.ZipFile(archive) as z:
        entries = [p for p in z.namelist() if p.split("/")[-1]==member]
        assert len(entries)==1,z.namelist()
        with z.open(entries[0]) as src, open(target,"xb") as dst:
            shutil.copyfileobj(src,dst)
    with open(target,"rb") as src:
        item["file_sha256"]=hashlib.file_digest(src,"sha256").hexdigest()
    print(name,item,flush=True)
Path("verified.json").write_text(json.dumps({"head":head,"run":run,"archives":pins},indent=2))
