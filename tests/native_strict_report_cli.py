#!/usr/bin/env python3
"""Actual native Strict report/check gate; no audit baseline or digest workflow."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class StrictReportGate(unittest.TestCase):
    cx: Path

    def test_strict_report_and_rejected_check(self):
        with tempfile.TemporaryDirectory(prefix="cx-strict-gate-") as temporary:
            root = Path(temporary)
            (root / "cx.toml").write_text("""
[package]
name = "strict-gate"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[safety]
mode = "strict"
[native]
kind = "app"
modules = false
sources = ["main.cpp"]
""", encoding="utf-8")
            source = root / "main.cpp"
            source.write_text("int main(){int value=1;return value==1?0:1;}\n", encoding="utf-8")

            def call(*args, expected=0):
                process = subprocess.run([str(self.cx), "--json", *args, "--offline"],
                    cwd=root, env={**os.environ, "NO_COLOR": "1"},
                    capture_output=True, text=True, timeout=150)
                self.assertEqual(process.returncode, expected,
                                 process.stdout + process.stderr)
                return json.loads(process.stdout)

            clean = call("inspect", "safety", "report")
            self.assertTrue(clean["ok"], clean)
            self.assertTrue(clean["complete"], clean)
            self.assertEqual(clean["translationUnits"], 1, clean)
            self.assertFalse(clean["completeMemorySafetyProof"], clean)
            self.assertEqual(clean["diagnostics"], [], clean)
            print("strict report:", json.dumps({key: clean[key] for key in
                ("ok", "complete", "translationUnits", "completeMemorySafetyProof")}),
                flush=True)

            # Compile-only diagnostic fixture. Never execute the rejected source.
            source.write_text("int load(int* p){return *p;}\nint main(){return 0;}\n",
                              encoding="utf-8")
            rejected = call("inspect", "safety", "report", expected=1)
            self.assertFalse(rejected["ok"], rejected)
            self.assertFalse(rejected["completeMemorySafetyProof"], rejected)
            diagnoses = [row for row in rejected["diagnostics"] if row.get("code") == "CX1003"]
            self.assertTrue(diagnoses, rejected)
            self.assertEqual(diagnoses[0]["category"], "pointer_deref")
            self.assertEqual(diagnoses[0]["use"]["line"], 1)
            gate = call("check", expected=1)
            self.assertFalse(gate["ok"], gate)
            self.assertTrue(any(row.get("code") == "CX1003" for row in gate["diagnostics"]), gate)
            print("strict report rejected:", json.dumps({
                "ok": rejected["ok"], "code": diagnoses[0]["code"],
                "category": diagnoses[0]["category"], "useLine": diagnoses[0]["use"]["line"],
                "completeMemorySafetyProof": rejected["completeMemorySafetyProof"]}), flush=True)
            print("strict check rejected: exit 1, CX1003", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True,
                        help="checkout-built native CX executable or its SDK wrapper")
    args = parser.parse_args()
    StrictReportGate.cx = args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
