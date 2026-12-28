"""Exercise pinned public projects using the published standard editors."""
import concurrent.futures
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import time
import urllib.request
import zipfile

PROJECTS = json.loads(Path(__file__).with_name("projects.json").read_text())
EDITOR = set("anticheat assettags coldstorage json multiuser_editor navimesh_export "
             "obfuscation semanticsearch trenchbroom warcry justaacp".split())
SKIP = {"town_sdk": "withdrawn", "dddbrowser": "withdrawn",
        "games_enet_webrtc": "unshipped", "xbox": "unshipped"}
WINDOWS_ONLY = {"inter_dvd", "livewallpaper", "screensaver"}
WINDOWS = os.name == "nt"
OS = "Windows" if WINDOWS else "Linux"
RESULTS = Path("results")


def version():
    value = os.environ["EDITOR_VERSION"].removeprefix("module-verification/")
    if not re.fullmatch(r"\d+\.\d+\.\d+", value):
        raise ValueError("Expected a public release number")
    return value


def fetch_project(name):
    sha = PROJECTS[name]
    if not re.fullmatch("[a-z0-9_]+", name) or not re.fullmatch("[a-f0-9]{40}", sha):
        raise ValueError(name)
    repo = name + "_module_tests"
    url = f"https://codeload.github.com/blazium-games/{repo}/zip/{sha}"
    for attempt in range(3):
        try:
            with urllib.request.urlopen(url, timeout=60) as response:
                archive = io.BytesIO(response.read())
            break
        except OSError:
            if attempt == 2:
                raise
            time.sleep(3)
    with zipfile.ZipFile(archive) as z:
        z.extractall("projects")
    Path("projects", f"{repo}-{sha}").rename(Path("projects", name))


def fetch():
    release = version()
    platform = "windows.64bit" if WINDOWS else "linux.x86_64"
    name = f"BlaziumEditor_v{release}_{platform}.zip"
    repo = "blazium-games/blazium"
    info = json.loads(subprocess.check_output(["gh", "api", f"repos/{repo}/releases/tags/v{release}"]))
    asset = next(a for a in info["assets"] if a["name"] == name)
    subprocess.run(["gh", "release", "download", f"v{release}", "-R", repo, "-p", name], check=True)
    with open(name, "rb") as f:
        digest = "sha256:" + hashlib.file_digest(f, "sha256").hexdigest()
    if digest != asset["digest"]:
        raise ValueError("Editor checksum mismatch")
    print(name, digest)
    with zipfile.ZipFile(name) as z:
        z.extractall("editor")
    # JustAACP exercises the public command line client using its local mock agent.
    cli = "blazium-cli-windows-x86_64.exe" if WINDOWS else "blazium-cli-linux-x86_64"
    sha = ("76129b0416bd89924aa17841a1f65642dc2b47d1e21993779a349049c4ff0481" if WINDOWS
           else "4ecaa8f68af4e7ce067639a7d4e77d3a76f3420e6a4457c093032cf8b14856a0")
    dest = Path("editor", cli)
    subprocess.run(["gh", "release", "download", "v0.1.58", "-R", "blazium-games/blazium-cli",
                    "-p", cli, "-O", str(dest)], check=True)
    with dest.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != sha:
            raise ValueError("CLI checksum mismatch")
    dest.chmod(0o755)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(fetch_project, sorted(PROJECTS.keys() - SKIP.keys())))
    RESULTS.mkdir()
    (RESULTS / "editor.json").write_text(json.dumps([release, OS, digest]))


# Only the two negative script tests intentionally provoke parser diagnostics.
# Require the failing source, diagnostic and test caller in the same backtrace.
_EXPECTED_PARSE = re.compile(
    r'^SCRIPT ERROR: Parse Error: (?:'
    r'Expected closing "\)" after function parameters\.\n\s*at: GDScript::reload '
    r'\((?:gdscript://-?\d+\.gd|res://tests/_gap_invalid\.gd):1\)(?P<invalid>)'
    r'|"yield" was removed in Godot 4\. Use "await" instead\.\n\s*at: GDScript::reload '
    r'\(res://tests/_gap_godot3\.gd:3\))'
    r'\n\s*GDScript backtrace \(most recent call first\):'
    r'\n\s*\[0\] execute_tool_direct \(res://tests/mcp_test_adapter\.gd:\d+\)'
    r'\n\s*\[1\] (?(invalid)test_create_script_validation_does_not_leave_a_broken_file'
    r'|test_godot3_script_write_names_the_replacement) \(res://tests/test_gap_fill_tools\.gd:\d+\)$',
    re.MULTILINE,
)


def classify(name, code, output):
    if code is None:
        return "timeout"
    if code < 0 or code > 255 or re.search(r"handle_crash|CrashHandlerException|Backtrace:", output):
        return "crash"
    failures = re.search(r"Failing Asserts:\s*(\d+|None!)", output)
    tests = re.search(r"Tests Run:\s*(\d+)", output)
    if failures and failures[1] not in ("0", "None!"):
        return f"fail ({failures[1]})"
    if name in ("justamcp", "justamcp_editor"):
        output = _EXPECTED_PARSE.sub("", output)
    if code or "SCRIPT ERROR:" in output:
        return "error"
    if failures and tests and int(tests[1]):
        return "pass"
    if name in ("analytics", "crash_reporter") and f"All {name}_module_test checks passed." in output:
        return "pass"
    return "no summary"


def public_log(text):
    # Generated client configurations may include a local test authorization header.
    return re.sub(r"(?i)\b(Bearer\s+|jamcp-)[A-Za-z0-9._~+/=-]+", "[redacted]", text)


def run(name, editor):
    cmd = [str(editor), "--headless"]
    if name in EDITOR or name == "justamcp_editor":
        cmd.append("--editor")
    cmd.extend(["--path", ".", "-s", "run_tests.gd"])
    env = {k: v for k, v in os.environ.items()
           if not re.search("TOKEN|SECRET|PASSWORD|GITHUB|ACTIONS_", k, re.I)}
    if name == "justaacp":
        env["BLAZIUM_CLI_BIN"] = str(next(Path("editor").glob("blazium-cli-*")).resolve())
        env["BLAZIUM_PYTHON"] = sys.executable
    if name == "crash_reporter":
        env["BLAZIUM_TEST_LOCAL_DUMP"] = "1"
    home = Path("home", name).resolve()
    for key in ("HOME", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"):
        (home / key).mkdir(parents=True)
        env[key] = str(home / key)
    log = RESULTS / (name + ".log")
    if name == "tiled_importer":
        # The map fixtures refer to generated scenes missing in clean checkouts.
        with (RESULTS / "tiled_import.log").open("wb") as f:
            result = subprocess.run([str(editor), "--headless", "--import", "--path", "."],
                                    cwd=Path("projects", name), env=env, stdout=f,
                                    stderr=subprocess.STDOUT, timeout=120)
            if result.returncode:
                print("ROW tiled_importer import failed", flush=True)
                return "import failed"
    with log.open("wb") as f:
        proc = subprocess.Popen(cmd, cwd=Path("projects", name), env=env, stdout=f,
                                stderr=subprocess.STDOUT, start_new_session=not WINDOWS)
        try:
            # The four catalog pagination calls can each wait 12 seconds per
            # page, after project import and the editor fixture checks.
            code = proc.wait(timeout=320)
        except subprocess.TimeoutExpired:
            if WINDOWS:
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(proc.pid)])
            else:
                os.killpg(proc.pid, signal.SIGKILL)
            proc.wait(timeout=10)
            code = None
    output = re.sub(r"\x1b\[[0-9;]*m", "", log.read_text(encoding="utf8", errors="replace"))
    if name in ("justamcp", "justamcp_editor"):
        output = public_log(output)
        log.write_text(output, encoding="utf8")
    state = classify(name, code, output)
    print(f"ROW {name} {state} exit={code}", flush=True)
    if state != "pass" and name not in ("justamcp", "justamcp_editor"):
        lines = [line for line in output.splitlines()
                 if re.search(r"FAIL|ERROR|Tests Run:|Failing Asserts:|crash", line, re.I)]
        for line in (lines[:12] or output.splitlines()[-6:]):
            print("   |", line[:300])
    if name in ("justamcp", "justamcp_editor"):
        calls = [line for line in output.splitlines() if "Catalog test (" in line]
        if calls:
            print("Last catalog call", calls[-1][:200])
    return state


def test():
    editor = max((p for p in Path("editor").rglob("*") if p.is_file()
                  and p.name.lower().startswith("blaziumeditor")), key=lambda p: p.stat().st_size).resolve()
    editor.chmod(0o755)
    rows = {}
    # Run the same catalog suite in both contexts. Keep separate fixtures,
    # user directories and logs so a failed run cannot change the next one.
    second = "justamcp_editor"
    shutil.copytree(Path("projects", "justamcp"), Path("projects", second))
    for name in [*PROJECTS, second]:
        if name in SKIP:
            rows[name] = SKIP[name]
        elif not WINDOWS and name in WINDOWS_ONLY:
            rows[name] = "Windows only"
        else:
            try:
                rows[name] = run(name, editor)
            except (OSError, subprocess.SubprocessError) as exc:
                print(f"ROW {name} harness error {exc}", flush=True)
                rows[name] = "harness error"
    (RESULTS / "rows.json").write_text(json.dumps(rows, indent=2))


# These released binaries cannot receive the fixes. Never carry exceptions to a
# different release, rebuilt archive, or updated test fixture.
_EDITOR_182 = {
    "Linux": "sha256:532fb4d40c49711d9f7c2bd621276fca8093a6d3760256a7c580909044ba2994",
    "Windows": "sha256:d7b3b9b6bac41890645bcafd3876ff51d8a79ee8b43b8ff92c30ce5132e9bd71",
}


def known_failure(name, state, release, platform, digest, output):
    if (release != "0.9.182" or platform not in _EDITOR_182 or digest != _EDITOR_182[platform]
            or PROJECTS["justamcp"] != "8c143606c1a4e36ac4f7ebaba6fa97a8e6ffb71c"):
        return None
    if "SCRIPT ERROR:" in _EXPECTED_PARSE.sub("", output):
        return None
    failures = [line.strip() for line in output.splitlines() if "[FAIL]" in line]
    if name == "justamcp" and state == "crash" and not failures:
        marker = ("handle_crash: Program crashed with signal 11" if platform == "Linux"
                  else "CrashHandlerException: Program crashed")
        calls = [line.strip() for line in output.splitlines() if "Catalog test (" in line]
        if calls and calls[-1] == "Catalog test (fixture): blazium_editor_state" and marker in output.splitlines():
            return 1228
    if (name == "justamcp_editor" and platform == "Linux" and state == "fail (3)"
            and re.findall(r"Tests Run:\s*(\d+)", output) == ["154"]
            and re.findall(r"Passing Asserts:\s*(\d+)", output) == ["20074"]
            and failures == [
                "[FAIL] Expected the existing JSON file to be updated (cannot make the client configuration private)",
                "[FAIL] Client configuration was unchanged",
                "[FAIL] Client configuration undo failed",
            ]):
        return 1303
    return None


def compare():
    data = {}
    artifacts = {}
    for path in Path("collected").glob("*/rows.json"):
        release, platform, digest = json.loads(path.with_name("editor.json").read_text())
        print(release, platform, digest)
        artifacts[release, platform] = (path.parent, digest)
        data[release, platform] = json.loads(path.read_text())
    keys = [(v, p) for v in ("0.9.83", version()) for p in ("Linux", "Windows")]
    lines = ["| Project | " + " | ".join(" ".join(key) for key in keys) + " |", "|---|" + "---|" * len(keys)]
    failed = False
    suites = {**PROJECTS, "justamcp_editor": PROJECTS["justamcp"]}
    for name, sha in suites.items():
        cells = [data.get(key, {}).get(name, "missing") for key in keys]
        expected = SKIP.get(name, "pass")
        for index in (2, 3):
            release, platform = keys[index]
            wanted = "Windows only" if platform == "Linux" and name in WINDOWS_ONLY else expected
            if cells[index] == wanted:
                continue
            ticket = None
            if name in ("justamcp", "justamcp_editor") and keys[index] in artifacts:
                directory, digest = artifacts[keys[index]]
                log = directory / f"{name}.log"
                if log.is_file():
                    ticket = known_failure(name, cells[index], release, platform, digest,
                                           log.read_text(encoding="utf8", errors="replace"))
            if ticket:
                cells[index] += f" (known #{ticket})"
            else:
                failed = True
        repo = "justamcp" if name == "justamcp_editor" else name
        link = f"https://github.com/blazium-games/{repo}_module_tests/tree/{sha}"
        lines.append(f"| [{name}]({link}) | " + " | ".join(cells) + " |")
    counts = []
    for key in keys:
        statuses = data.get(key, {}).values()
        total = sum(v not in ("Windows only", "withdrawn", "unshipped") for v in statuses)
        counts.append(f"{sum(v == 'pass' for v in statuses)}/{total}" if total else "missing")
    lines.append("| **Passed** | " + " | ".join(counts) + " |")
    summary = "\n".join(lines) + "\n"
    print(summary)
    Path(os.environ["GITHUB_STEP_SUMMARY"]).write_text(summary, encoding="utf8")
    if failed or not all(key in data for key in keys):
        sys.exit("Target failures or incomplete comparison. See job artifacts for logs.")


if __name__ == "__main__":
    {"fetch": fetch, "test": test, "compare": compare}[sys.argv[1]]()
