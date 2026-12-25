#!/usr/bin/env python3
"""A stage without its required real input must fail, never claim PASS."""
from pathlib import Path
import subprocess
import sys
import unittest

RUNNER = Path(__file__).with_name("doc_ci.py")


class InputContract(unittest.TestCase):
    def test_unavailable_stages_fail(self):
        for stage in ("manual", "browser"):
            with self.subTest(stage=stage):
                result = subprocess.run(
                    [sys.executable, str(RUNNER), "--stage", stage],
                    capture_output=True, text=True, check=False)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("requires", result.stderr)
                self.assertNotIn("PASS documentation stage:", result.stdout)


if __name__ == "__main__":
    unittest.main()
