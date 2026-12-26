#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure observer contract only; no synthetic actual acceptance."""
import unittest
from s32_native_byte_text_observe import COUNTERS, byte_work

class ObserverTest(unittest.TestCase):
    def test_accepted_requires_byte_regions_and_access(self):
        summary = dict.fromkeys(COUNTERS, 1)
        summary.update(accepted=True, errors=0, arrayPhysicalRegions=64, bytePhysicalRegions=64)
        self.assertEqual(byte_work(summary, True)["bytePhysicalRegions"], 64)
        for name in COUNTERS:
            invalid = dict(summary)
            del invalid[name]
            with self.subTest(name=name), self.assertRaises(AssertionError):
                byte_work(invalid, True)
        for key in ("bytePhysicalRegions", "byteReadChecks", "byteWriteChecks"):
            invalid = dict(summary)
            invalid[key] += 1
            with self.subTest(key=key), self.assertRaises(AssertionError):
                byte_work(invalid, True)

    def test_rejected_zero_work_valid(self):
        summary = dict.fromkeys(COUNTERS, 0)
        summary.update(accepted=False, errors=1)
        self.assertEqual(byte_work(summary, False)["bytePhysicalRegions"], 0)
        summary["byteReadChecks"] = False
        with self.assertRaises(AssertionError):
            byte_work(summary, False)

if __name__ == "__main__":
    unittest.main()
