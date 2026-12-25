#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise actual installed CPS conditional usage through ordinary native commands."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

CX = FIXTURE = None


class ConditionalInstalledCps(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx-cps-conditional-")
        self.addCleanup(arena.cleanup)
        root = Path(arena.name) / "fixture"
        shutil.copytree(FIXTURE, root)
        self.project = root / "project"
        self.descriptor = root / "installed/lib/cps/Demo/Demo.cps"
        self.package = json.loads(self.descriptor.read_text(encoding="utf-8"))
        self.rules = [
            {"when": {"configuration": "Debug", "language": "cpp", "platform": {"kernel": "linux"}},
             "usage": {"definitions": {"cpp": {"CONDITIONAL_VALUE": "11"}}}},
            {"when": {"configuration": "Release", "language": "cpp", "platform": {"kernel": "linux"}},
             "usage": {"definitions": {"cpp": {"CONDITIONAL_VALUE": "22"}}}},
            {"when": {"platform": {"kernel": "windows"}},
             "usage": {"compile_requires": [":missing@@"]}},
        ]
        self.package["components"]["headers"]["x_cx_conditional_usage"] = self.rules

    def prepare(self, configuration, expected):
        self.descriptor.write_text(json.dumps(self.package), encoding="utf-8")
        if configuration == "Release":
            manifest = self.project / "cx.toml"
            manifest.write_text(manifest.read_text(encoding="utf-8").replace(
                'configuration = "Debug"', 'configuration = "Release"'), encoding="utf-8")
        (self.project / "main.cpp").write_text(
            "#include <demo.hpp>\n"
            "#ifndef CONDITIONAL_VALUE\n#error missing selected conditional usage\n#endif\n"
            f"static_assert(CONDITIONAL_VALUE == {expected});\n"
            f"int main() {{ return demo_answer() == 42 && CONDITIONAL_VALUE == {expected} ? 0 : 1; }}\n",
            encoding="utf-8")

    def invoke(self, command):
        return subprocess.run([str(CX), command, "--offline", "--json", "--compiler", "cxc"],
                              cwd=self.project, capture_output=True, text=True, timeout=120,
                              env={**os.environ, "NO_COLOR": "1"})

    def positive(self, configuration, expected, rule):
        self.prepare(configuration, expected)
        plan = self.invoke("plan")
        self.assertEqual(plan.returncode, 0, plan.stderr + plan.stdout)
        self.assertIn(f"CONDITIONAL_VALUE={expected}", plan.stdout)
        self.assertNotIn(f"CONDITIONAL_VALUE={33-expected}", plan.stdout)
        # Unmatched Windows-only component deliberately has no descriptor entry:
        # ordinary build and actual execution must still succeed.
        build = self.invoke("build")
        self.assertEqual(build.returncode, 0, build.stderr + build.stdout)
        result = self.invoke("run")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        report = json.loads(result.stdout)
        self.assertEqual(report["format"], "cx-process/1")
        self.assertEqual(report["exitCode"], 0)
        self.assertTrue(report["ok"])

    def test_debug_condition_reaches_compiler(self):
        self.positive("Debug", 11, 0)

    def test_release_condition_reaches_compiler(self):
        self.positive("Release", 22, 1)

    def test_matching_missing_component_rejected(self):
        self.rules[-1]["when"]["platform"]["kernel"] = "linux"
        self.prepare("Debug", 11)
        result = self.invoke("plan")
        self.assertNotEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("missing", (result.stdout+result.stderr).lower())

    def test_unknown_usage_rejected_even_when_unmatched(self):
        self.rules[-1]["usage"]["unknown-field"] = "unsupported"
        self.prepare("Debug", 11)
        result = self.invoke("plan")
        self.assertNotEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("Unsupported conditional usage field", result.stdout+result.stderr)
        self.assertIn("unknown-field", result.stdout+result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--fixture", required=True, type=Path)
    args, extra = parser.parse_known_args()
    CX, FIXTURE = args.cx.resolve(), args.fixture.resolve()
    unittest.main(argv=[__file__, *extra])
