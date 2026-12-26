#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure observer contract only, not Native proof."""
import unittest
from s31_native_scalar_collections_observe import ARRAY_COUNTERS, array_work

class ObserverTest(unittest.TestCase):
    def test_accepted_requires_selected_cells(self):
        summary = dict.fromkeys(ARRAY_COUNTERS, 1)
        summary.update(accepted=True, errors=0, arrayPhysicalRegions=16)
        self.assertEqual(array_work(summary, True)["arrayPhysicalRegions"], 16)
        for name in ARRAY_COUNTERS:
            invalid = dict(summary)
            del invalid[name]
            with self.subTest(name=name), self.assertRaises(AssertionError):
                array_work(invalid, True)
        for invalid in (0, 15, 17):
            summary["arrayPhysicalRegions"] = invalid
            with self.assertRaises(AssertionError):
                array_work(summary, True)

    def test_rejected_zero_work_valid(self):
        summary = dict.fromkeys(ARRAY_COUNTERS, 0)
        summary.update(accepted=False, errors=1)
        self.assertEqual(array_work(summary, False)["arrayBoundsChecks"], 0)
        summary["arrayReadChecks"] = False
        with self.assertRaises(AssertionError):
            array_work(summary, False)

if __name__ == "__main__":
    unittest.main()
