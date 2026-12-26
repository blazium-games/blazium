#!/usr/bin/env python3
"""Run the engine's unit tests, and fail when no test ran.

Usage: python misc/scripts/run_unit_tests.py <binary> [arguments for the binary]

The exit code of the binary alone is not enough. A run that stops before its
first test, or a filter that matches nothing, would look like a success.
"""

import os
import re
import subprocess
import sys


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: run_unit_tests.py <binary> [arguments for the binary]")
        return 2

    process = subprocess.Popen(
        [os.path.abspath(sys.argv[1]), *sys.argv[2:]],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    assert process.stdout is not None

    ran = 0
    for line in process.stdout:
        sys.stdout.buffer.write(line)
        sys.stdout.buffer.flush()
        text = re.sub(r"\x1b\[[0-9;]*m", "", line.decode("utf-8", "replace"))
        summary = re.search(r"\[doctest\] test cases:\s*(\d+)\s*\|", text)
        if summary:
            ran = int(summary.group(1))

    status = process.wait()
    if status != 0:
        print(f"ERROR: The unit tests ended with code {status}.")
        # A negative code means the process was ended by a signal.
        return status if 0 < status < 256 else 1
    if ran == 0:
        print("ERROR: No unit test ran.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
