"""Normal cx-test project command cases; source only, no commands run on import.

An explicit future invocation supplies a real CX executable and the real CX
workspace containing the cx-test-example member. Its normal native build,
installed compiler requirements and diagnostics apply without a fake compiler.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import unittest
from pathlib import Path


class CxTestProjectCommands(unittest.TestCase):
    cx: str
    workspace: Path
    cxc: str | None = None
    package: str = "cx-test-example"

    def invoke(self, *options: str) -> subprocess.CompletedProcess[str]:
        environment = {**os.environ, "NO_COLOR": "1"}
        if self.cxc:
            environment["CX_CXC"] = self.cxc
        return subprocess.run(
            [self.cx, "test", "-p", self.package, "--json", *options],
            cwd=self.workspace, capture_output=True, text=True, encoding="utf-8",
            check=False, timeout=180, shell=False, env=environment,
        )

    def envelope(self, execution: subprocess.CompletedProcess[str], exit_code: int = 0) -> tuple[dict, dict]:
        self.assertEqual(execution.returncode, exit_code, execution.stderr or execution.stdout)
        report = json.loads(execution.stdout)
        self.assertEqual(report["command"], "test")
        runner = report["unitRunners"][f"{self.package}/unit"]
        self.assertEqual(runner["runner"], "cx-test")
        self.assertEqual(runner["exitCode"], exit_code)
        self.assertEqual(runner["report"]["exit_code"], exit_code)
        self.assertEqual(runner["problem"], "")
        self.assertEqual(runner["arguments"][:2], ["--format", "json"])
        return report, runner

    def test_normal_native_target_builds_and_runs_registry(self) -> None:
        report, runner = self.envelope(self.invoke())
        identifier = f"{self.package}/unit/arithmetic/passes"
        self.assertEqual(report["passed"], 1)
        self.assertEqual(report["failed"], 0)
        self.assertEqual(report["cases"][identifier]["outcome"], "passed")
        self.assertEqual(runner["report"]["selected"], 1)
        self.assertTrue(runner["report"]["tests"][0]["teardown_completed"])
        self.assertIsInstance(runner["report"]["elapsed_ns"], int)

    def test_real_failure_and_skip_replace_manifest_name_selector(self) -> None:
        failed, failed_runner = self.envelope(self.invoke("--filter", "fails"), 1)
        self.assertEqual(failed["failed"], 1)
        events = failed_runner["report"]["tests"][0]["events"]
        self.assertTrue(any(event["kind"] == "assertion" and not event["passed"] for event in events))
        self.assertTrue(any(event.get("fatal") for event in events))
        skipped, skipped_runner = self.envelope(self.invoke("--filter", "skips"))
        self.assertEqual(skipped["passed"], 0)
        self.assertEqual(skipped["skipped"], 1)
        self.assertEqual(skipped_runner["report"]["tests"][0]["status"], "skipped")

    def test_cli_repeat_and_tag_reach_actual_registered_case(self) -> None:
        report, runner = self.envelope(self.invoke("--tag", "fast", "--repeat", "2"))
        row = report["cases"][f"{self.package}/unit/arithmetic/passes"]
        self.assertEqual(report["passed"], 1, "outer report counts stable logical cases")
        self.assertEqual(runner["report"]["passed"], 2, "inner report counts actual repetitions")
        self.assertEqual([part["repetition"] for part in row["repetitions"]], [0, 1])
        self.assertTrue(all(part["setup_completed"] and part["teardown_completed"] for part in row["repetitions"]))

    def test_seed_and_invocation_budget_reach_the_real_runner(self) -> None:
        report, runner = self.envelope(self.invoke("--case", f"{self.package}/unit/arithmetic/passes", "--seed", "0", "--max-invocations", "1"))
        arguments = runner["arguments"]
        self.assertEqual(arguments[arguments.index("--seed")+1], "0")
        self.assertEqual(arguments[arguments.index("--max-invocations")+1], "1")
        self.assertEqual(runner["report"]["seed"], 0)

    def test_case_identifier_reaches_exact_runner_id(self) -> None:
        identifier = f"{self.package}/unit/arithmetic/skips"
        report, runner = self.envelope(self.invoke("--case", identifier))
        self.assertEqual(set(report["cases"]), {identifier})
        self.assertIn("--id", runner["arguments"])
        self.assertIn("arithmetic/skips", runner["arguments"])
        self.assertEqual(report["skipped"], 1)

    def test_list_reports_target_configuration_without_inventing_registry_facts(self) -> None:
        execution = self.invoke("--list")
        self.assertEqual(execution.returncode, 0, execution.stderr)
        listed = json.loads(execution.stdout)
        self.assertEqual(listed["format"], "cx-test-list/1")
        target = listed["cases"][f"{self.package}/unit"]
        self.assertEqual(target["kind"], "runner-target")
        self.assertIn("no test executable was run", target["discovery"])
        self.assertNotIn("unitRunners", listed)

    def test_empty_selection_and_unsupported_per_unit_module_filter_fail(self) -> None:
        empty = self.invoke("--filter", "does-not-exist")
        self.assertNotEqual(empty.returncode, 0)
        report = json.loads(empty.stdout)
        self.assertIn("no tests selected", report["unitRunners"][f"{self.package}/unit"]["problem"])
        unsupported = self.invoke("--module", "example.module")
        self.assertNotEqual(unsupported.returncode, 0)
        self.assertIn("per-unit module", unsupported.stdout + unsupported.stderr)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--workspace", type=Path, required=True)
    parser.add_argument("--cxc")
    parser.add_argument("--package", default="cx-test-example")
    options, rest = parser.parse_known_args()
    CxTestProjectCommands.cx = str(Path(options.cx).resolve())
    CxTestProjectCommands.workspace = options.workspace.resolve()
    CxTestProjectCommands.cxc = str(Path(options.cxc).resolve()) if options.cxc else None
    CxTestProjectCommands.package = options.package
    unittest.main(argv=[__file__, *rest])


if __name__ == "__main__":
    main()
