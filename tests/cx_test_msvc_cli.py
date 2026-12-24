"""Opt-in normal MSVC cx-test command cases. Source only; nothing runs on import.

Supply a real local CX and a prepared local MSVC project based on the source
fixture, with actual cx-test headers/library/materials and an installed toolchain.
No simulated compiler, generated result, tool discovery probe or network is used
by this test source to substitute for that normal project build.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import unittest
from pathlib import Path


@unittest.skipUnless(os.name == "nt", "real MSVC process execution requires Windows")
class MsvcCxTestCommands(unittest.TestCase):
    cx: str
    project: Path
    prefix: str
    package: str | None = None

    def invoke(self, *options: str) -> subprocess.CompletedProcess[str]:
        arguments = [self.cx, "test", "--json"]
        if self.package:
            arguments += ["-p", self.package]
        return subprocess.run(
            [*arguments, *options], cwd=self.project, capture_output=True,
            text=True, encoding="utf-8", check=False, shell=False, timeout=180,
            env={**os.environ, "NO_COLOR": "1"},
        )

    def result(self, execution: subprocess.CompletedProcess[str], code: int = 0) -> dict:
        self.assertEqual(execution.returncode, code, execution.stdout or execution.stderr)
        result = json.loads(execution.stdout)
        self.assertEqual(result["format"], "cx-msvc-test/1")
        self.assertTrue(result["build"]["success"])
        runner = result["unitRunners"][self.prefix]
        self.assertEqual(runner["exitCode"], code)
        self.assertEqual(runner["nativeExitCode"], code)
        self.assertEqual(runner["problem"], "")
        self.assertIn("cx-test fixture stderr", runner["stderr"])
        return result

    def test_real_product_and_seed_budget_reach_registry(self) -> None:
        result = self.result(self.invoke("--filter", "passes"))
        runner = result["unitRunners"][self.prefix]
        self.assertEqual(result["passed"], 1)
        self.assertEqual(runner["report"]["seed"], 0)
        self.assertIn("--max-invocations", runner["arguments"])
        self.assertEqual(len(result["cases"][self.prefix + "/local/passes"]["repetitions"]), 2)

    def test_real_assertion_failure_preserves_fatal_event(self) -> None:
        result = self.result(self.invoke("--filter", "fails"), 1)
        case = result["cases"][self.prefix + "/local/fails"]
        self.assertEqual(result["failed"], 1)
        self.assertTrue(case["repetitions"][0]["events"][0]["fatal"])

    def test_exact_case_selects_real_skip(self) -> None:
        result = self.result(self.invoke("--case", self.prefix + "/local/skips"))
        self.assertEqual(result["skipped"], 1)
        self.assertEqual(set(result["cases"]), {self.prefix + "/local/skips"})

    def test_target_listing_does_not_claim_unit_execution(self) -> None:
        execution = self.invoke("--list")
        self.assertEqual(execution.returncode, 0, execution.stdout or execution.stderr)
        result = json.loads(execution.stdout)
        self.assertEqual(result["format"], "cx-test-list/1")
        self.assertEqual(result["cases"][self.prefix]["kind"], "runner-target")
        self.assertNotIn("build", result)
        self.assertNotIn("unitRunners", result)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--project", required=True, type=Path)
    parser.add_argument("--prefix", default="cx-test-msvc-fixture/unit")
    parser.add_argument("--package")
    options, rest = parser.parse_known_args()
    MsvcCxTestCommands.cx = str(Path(options.cx).resolve())
    MsvcCxTestCommands.project = options.project.resolve()
    MsvcCxTestCommands.prefix = options.prefix
    MsvcCxTestCommands.package = options.package
    unittest.main(argv=[__file__, *rest])


if __name__ == "__main__":
    main()
