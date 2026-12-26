"""Run the fixture pack in a fresh desktop release or debug export template."""

from __future__ import annotations

import argparse
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def exception_thread(dump: bytes, abort: bool = False, *, windows_code: int | None = None) -> int:
    """Read the exception stream and verify its thread exists in the thread list."""
    if dump[:4] != b"MDMP":
        raise ValueError("not a minidump")
    count, directory = struct.unpack_from("<II", dump, 8)
    threads: set[int] = set()
    fault = None
    for index in range(count):
        kind, size, offset = struct.unpack_from("<III", dump, directory + index * 12)
        if offset + size > len(dump):
            raise ValueError("truncated minidump stream")
        if kind == 3:  # ThreadListStream
            entries = struct.unpack_from("<I", dump, offset)[0]
            if 4 + entries * 48 > size:
                raise ValueError("truncated thread list")
            for i in range(entries):
                threads.add(struct.unpack_from("<I", dump, offset + 4 + 48 * i)[0])
        if kind == 6:  # ExceptionStream
            if size < 168 or fault is not None:
                raise ValueError("invalid exception stream")
            fault = int(struct.unpack_from("<I", dump, offset)[0])
            code = struct.unpack_from("<I", dump, offset + 8)[0]
            expected: tuple[int, ...] = (signal.SIGABRT,) if abort else (11, 0xC0000005)
            if windows_code is not None:
                expected = (windows_code,)
            if code not in expected:
                raise ValueError(f"unexpected exception code {code:#x}")
    if not fault or fault not in threads:
        raise ValueError("missing faulting thread")
    return fault


def run_case(template: Path, pack: Path, mode: str) -> None:
    with tempfile.TemporaryDirectory(prefix="blazium-capture-") as tmp:
        root = Path(tmp).resolve()
        game = root / ("fixture.exe" if os.name == "nt" else "fixture")
        shutil.copyfile(template, game)
        game.chmod(0o700)
        shutil.copyfile(pack, root / "fixture.pck")
        env = os.environ.copy()
        for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "APPDATA", "LOCALAPPDATA"):
            env[key] = str(root)
        env["CAPTURE_FIXTURE_ROOT"] = str(root)
        with subprocess.Popen(
            [str(game), "--headless", "--", mode],
            env=env,
            cwd=root,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        ) as child:
            try:
                if mode == "abort":
                    deadline = time.monotonic() + 12
                    while child.poll() is None and time.monotonic() < deadline:
                        if any(path.read_bytes() == b"abort" for path in root.rglob("started")):
                            child.send_signal(signal.SIGABRT)
                            break
                        time.sleep(0.05)
                output, _ = child.communicate(timeout=30)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
                raise ValueError("template failed to exit within 30 seconds")
            if not any(path.read_text() == mode for path in root.rglob("started")):
                raise ValueError("fixture never reached capture: " + output.decode(errors="replace")[-700:])
            dumps = list(root.rglob("*.dmp"))
            if len(dumps) != 1:
                raise ValueError(f"expected one dump, got {len(dumps)} (exit {child.returncode})")
            thread = exception_thread(dumps[0].read_bytes(), abort=mode == "abort")
            # On Linux the initial thread ID is the process ID. Windows IDs are independent.
            if sys.platform.startswith("linux") and mode != "abort" and (thread == child.pid) != (mode == "main"):
                raise ValueError(f"wrong faulting thread {thread} for process {child.pid}")
            print(f"{mode}: one dump, exception thread {thread}, process {child.pid}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("template", type=Path)
    parser.add_argument("pack", type=Path)
    args = parser.parse_args()
    failed = False
    modes = ["main", "worker"]
    if sys.platform.startswith("linux"):
        modes.append("abort")
    for mode in modes:
        try:
            run_case(args.template, args.pack, mode)
        except (OSError, ValueError, struct.error) as error:
            print(f"{mode}: {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
