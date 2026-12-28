"""Build the engine's Windows crash bridge and fault disposable children."""

import subprocess
import tempfile
from pathlib import Path

from run import exception_thread

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BRIDGE = ROOT / "modules/crash_reporter"
BREAKPAD = ROOT / "thirdparty/breakpad/src"


def build(directory: Path) -> Path:
    exe = directory / "windows_fault.exe"
    subprocess.run(
        [
            "cl",
            "/nologo",
            "/std:c++17",
            "/O2",
            "/EHsc",
            "/MT",
            "/DUNICODE",
            "/D_UNICODE",
            "/D_SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING",
            "/DBREAKPAD_NO_TERMINATE_THREAD",
            "/DUSE_BREAKPAD",
            "/DWINDOWS_ENABLED",
            f"/I{ROOT}",
            f"/I{BRIDGE}",
            f"/I{BREAKPAD}",
            HERE / "windows_fault.cpp",
            BRIDGE / "breakpad_linuxbsd_windows.cpp",
            BREAKPAD / "client/windows/handler/exception_handler.cc",
            BREAKPAD / "client/windows/crash_generation/crash_generation_client.cc",
            BREAKPAD / "common/windows/guid_string.cc",
            BREAKPAD / "common/windows/string_utils.cc",
            f"/Fe:{exe}",
            "/link",
            "advapi32.lib",
            "user32.lib",
            "dbghelp.lib",
            "rpcrt4.lib",
        ],
        cwd=directory,
        check=True,
    )
    return exe


def check(exe: Path, thread: str, mode: str) -> None:
    with tempfile.TemporaryDirectory() as directory:
        child = subprocess.run(
            [exe, "--disposable-fixture", thread, mode], cwd=directory, capture_output=True, timeout=30
        )
        tid = int(child.stdout.strip())
        dumps = list(Path(directory).glob("*.dmp"))
        codes = {"abort": 0x40000015, "stack": 0xC00000FD, "restart": 0x40000015}
        if mode in codes:
            if child.returncode == 0 or len(dumps) != 1:
                raise RuntimeError(f"{thread} {mode}: exit {child.returncode}, {len(dumps)} dumps")
            fault = exception_thread(dumps[0].read_bytes(), windows_code=codes[mode])
            if fault != tid:
                raise RuntimeError(f"{thread} {mode}: expected thread {tid}, got {fault}")
        elif mode == "disabled":
            if dumps or child.returncode in (0, 42):
                raise RuntimeError(f"{thread}: capture still active after shutdown")
        elif dumps or child.returncode != 42:
            raise RuntimeError(f"{thread} {mode}: unexpected handler or dump, exit {child.returncode}")
        print(f"PASS {thread} {mode}: thread {tid}, {len(dumps)} dumps")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as scratch:
        binary = build(Path(scratch))
        for location in ("main", "worker"):
            for case in ("abort", "stack", "disabled", "previous", "replacement", "restart"):
                check(binary, location, case)
