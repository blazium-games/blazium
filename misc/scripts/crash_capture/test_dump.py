"""Test the dump checks without crashing anything."""

import signal
import struct
import unittest

from run import exception_thread


def sample(code: int = 11, thread: int = 24) -> bytes:
    data = bytearray(276)
    struct.pack_into("<4sIII", data, 0, b"MDMP", 0, 2, 32)
    struct.pack_into("<III", data, 32, 3, 52, 56)
    struct.pack_into("<III", data, 44, 6, 168, 108)
    struct.pack_into("<II", data, 56, 1, 24)
    struct.pack_into("<III", data, 108, thread, 0, code)
    return bytes(data)


class DumpTests(unittest.TestCase):
    def test_linux_and_windows(self) -> None:
        for code in (11, 0xC0000005):
            self.assertEqual(exception_thread(sample(code)), 24)

    def test_abort_is_distinct_from_access_violation(self) -> None:
        self.assertEqual(exception_thread(sample(signal.SIGABRT), abort=True), 24)
        with self.assertRaises(ValueError):
            exception_thread(sample(signal.SIGABRT))
        with self.assertRaises(ValueError):
            exception_thread(sample(), abort=True)

    def test_windows_exception_codes(self) -> None:
        for code in (0x40000015, 0xC00000FD):
            self.assertEqual(exception_thread(sample(code), windows_code=code), 24)
            with self.assertRaises(ValueError):
                exception_thread(sample(0xC0000005), windows_code=code)

    def test_bad_capture(self) -> None:
        for data in (b"", sample()[:-1], sample(thread=25), sample(code=0)):
            with self.assertRaises(ValueError):
                exception_thread(data)
