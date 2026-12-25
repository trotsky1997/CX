"""Source-only cases for the normal read-only CX plan entry.

An explicit future invocation supplies CX and its local host target. No build,
compiler identity command or GPU availability query is requested by these cases.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import Sequence


class CompileDevicePlan(unittest.TestCase):
    cx: str
    target: str

    def plan(self, manifest: str, *arguments: str) -> dict:
        with tempfile.TemporaryDirectory(prefix="cx-compile-device-plan-") as directory:
            root = Path(directory)
            (root / "cx.toml").write_text(manifest, encoding="utf-8")
            (root / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
            result = subprocess.run([self.cx, "project", "plan", "--json", "--offline", "--target", self.target, *arguments],
                cwd=root, text=True, encoding="utf-8", capture_output=True, check=False, timeout=15,
                shell=False, env={**os.environ, "NO_COLOR": "1"})
            self.assertEqual(result.returncode, 0, result.stderr or result.stdout)
            report = json.loads(result.stdout)
            self.assertTrue(report["readOnly"])
            for tool in report.get("tools", {}).values():
                self.assertFalse(tool.get("executed", False))
            return report

    def manifest(self, mode: str | None, compiler: str = "cxc", extra: str = "", safety: str = "legacy") -> str:
        device = f'compile-device = "{mode}"\n' if mode is not None else ""
        return ('[package]\nname = "compile-device-example"\nversion = "0.1.0"\ncpp = 23\n'
                f'[toolchain]\ncompiler = "{compiler}"\n{device}'
                f'[safety]\nmode = "{safety}"\n'
                '[native]\nkind = "app"\nsources = ["main.cpp"]\n' + extra)

    def test_historical_default_cpu_and_actual_native_gpu_request(self) -> None:
        self.assertNotIn("compileDevice", self.plan(self.manifest(None)))
        cpu = self.plan(self.manifest("cpu"))["compileDevice"]
        self.assertEqual((cpu["requested"], cpu["selected"], cpu["backend"]), ("cpu", "cpu", None))
        gpu = self.plan(self.manifest("gpu"))["compileDevice"]
        self.assertEqual((gpu["requested"], gpu["selected"], gpu["backend"]), ("gpu", "gpu", "native"))
        self.assertEqual(gpu["availability"], "reported-by-selected-driver")

    def test_auto_preserves_required_hosted_safety_and_explicit_gpu_is_blocked(self) -> None:
        auto = self.plan(self.manifest("auto", safety="strict"))["compileDevice"]
        self.assertEqual((auto["requested"], auto["selected"], auto["backend"]), ("auto", "cpu", "gcc"))
        self.assertIn("semantic safety", auto["reason"])
        blocked = self.plan(self.manifest("gpu", safety="strict"))["compileDevice"]
        self.assertEqual(blocked["status"], "blocked")
        self.assertIn("semantic safety", blocked["reason"])

    def test_cli_precedence_and_target_overlay_are_consumed_by_normal_plan(self) -> None:
        cpu = self.plan(self.manifest("gpu"), "--compile-device", "cpu")["compileDevice"]
        self.assertEqual(cpu["requested"], "cpu")
        overlay = f'\n[target.{self.target}.toolchain]\ncompile-device = "cpu"\n'
        cpu = self.plan(self.manifest("gpu", extra=overlay))["compileDevice"]
        self.assertEqual(cpu["selected"], "cpu")

    def test_external_compilers_do_not_claim_or_receive_a_cxc_gpu_stage(self) -> None:
        for compiler in ("gcc", "clang", "msvc"):
            cpu = self.plan(self.manifest("auto", compiler=compiler))["compileDevice"]
            self.assertEqual((cpu["selected"], cpu["backend"]), ("cpu", None))
            blocked = self.plan(self.manifest("gpu", compiler=compiler))["compileDevice"]
            self.assertEqual(blocked["status"], "blocked")
            self.assertIn("CXC native", blocked["reason"])


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, metavar="LOCAL_EXE")
    parser.add_argument("--target", required=True, help="the explicit local host target, e.g. windows-x64-gnu")
    options = parser.parse_args(argv)
    CompileDevicePlan.cx = str(Path(options.cx).resolve())
    CompileDevicePlan.target = options.target
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(CompileDevicePlan))
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
