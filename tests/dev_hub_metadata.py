#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Windows read-sharing controls for owned hub metadata publication."""
import ctypes
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import dev_hub as hub
import dev_hub_projects as projects


@unittest.skipUnless(os.name == "nt", "Windows native file sharing")
class Metadata(unittest.TestCase):
    def hold_reader(self, path, duration):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
        kernel.CreateFileW.restype = ctypes.c_void_p
        kernel.CloseHandle.argtypes = [ctypes.c_void_p]
        kernel.CloseHandle.restype = ctypes.c_int
        handle = kernel.CreateFileW(str(path), 0x80000000, 3, None, 3, 0x80, None)
        if handle == ctypes.c_void_p(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())
        timer = threading.Timer(duration, lambda: kernel.CloseHandle(handle))
        timer.start()
        return timer

    def test_short_real_reader_does_not_lose_new_metadata(self):
        with tempfile.TemporaryDirectory(prefix="cx-hub-sharing-") as directory:
            for write in (hub.atomic, projects._write):
                with self.subTest(writer=write.__module__):
                    path = Path(directory) / (write.__module__ + ".json")
                    write(path, {"epoch": 1})
                    timer = self.hold_reader(path, 0.09)
                    try:
                        start = time.monotonic()
                        write(path, {"epoch": 2})
                        self.assertLess(time.monotonic() - start, 0.6)
                    finally:
                        timer.join()
                    self.assertEqual(json.loads(path.read_bytes()), {"epoch": 2})

    def test_persistent_reader_reports_failure_and_keeps_original(self):
        with tempfile.TemporaryDirectory(prefix="cx-hub-sharing-") as directory:
            for write in (hub.atomic, projects._write):
                with self.subTest(writer=write.__module__):
                    path = Path(directory) / (write.__module__ + ".json")
                    write(path, {"epoch": 1})
                    timer = self.hold_reader(path, 0.6)
                    try:
                        with self.assertRaises(PermissionError):
                            write(path, {"epoch": 2})
                    finally:
                        timer.join()
                    self.assertEqual(json.loads(path.read_bytes()), {"epoch": 1})
                    self.assertFalse(list(Path(directory).glob("*.tmp")))


if __name__ == "__main__":
    unittest.main()
