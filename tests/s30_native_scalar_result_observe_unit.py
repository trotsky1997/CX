#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Only the pure proof-observer contract; never claims synthetic Native proof."""
import unittest
from s30_native_scalar_result_observe import UNION_COUNTERS, union_work

class ObserverTest(unittest.TestCase):
    def test_accepted_must_have_actual_members(self):
        summary = dict.fromkeys(UNION_COUNTERS, 1)
        summary.update(accepted=True, errors=0)
        self.assertEqual(union_work(summary, True)["unionReadChecks"], 1)
        for name in UNION_COUNTERS:
            with self.subTest(name=name):
                invalid = dict(summary)
                del invalid[name]
                with self.assertRaises(AssertionError):
                    union_work(invalid, True)
        summary["unionReadChecks"] = 0
        with self.assertRaises(AssertionError):
            union_work(summary, True)

    def test_rejected_zero_work_valid(self):
        summary = dict.fromkeys(UNION_COUNTERS, 0)
        summary.update(accepted=False, errors=1)
        self.assertEqual(union_work(summary, False)["unionReadChecks"], 0)
        summary["unionReadChecks"] = False
        with self.assertRaises(AssertionError):
            union_work(summary, False)

if __name__ == "__main__":
    unittest.main()
