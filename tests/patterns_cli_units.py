#!/usr/bin/env python3
"""Black-box unit tests for cx's JSON pattern commands.

Run with: python tests/patterns_cli_units.py --cx path/to/cx
"""

import argparse
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


class PatternsCliTests(unittest.TestCase):
    def run_pattern(self, operation, payload):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            input_path = root / "input.json"
            input_path.write_text(json.dumps(payload), encoding="utf-8")
            command = [
                self.cx,
                "project", "patterns",
                operation,
                "--root",
                str(root),
                "--from",
                str(input_path),
            ]
            return subprocess.run(
                command,
                cwd=root,
                text=True,
                capture_output=True,
                check=False,
            )

    def run_explain(self, specification, candidates):
        completed = self.run_pattern(
            "explain", {"specification": specification, "candidates": candidates}
        )
        self.assertEqual(completed.returncode, 0, completed.stderr)
        return json.loads(completed.stdout)

    def test_explain_distinguishes_literal_and_regex(self):
        result = self.run_explain(
            {"include": ["src/*.cpp", {"regex": "^src/.*\\.cpp$"}]},
            ["src/*.cpp", "src/main.cpp", "src/main.hpp"],
        )

        self.assertEqual(result["schema"], "cx-pattern-explanation/1")
        self.assertEqual(result["candidateCount"], 3)
        self.assertEqual(result["selectedCount"], 2)
        exact, regex, other = result["candidates"]
        self.assertTrue(exact["selected"])
        self.assertEqual(
            [(m["kind"], m["ordinal"], m["fieldPath"]) for m in exact["includeMatches"]],
            [("literal", 0, "include[0]")],
        )
        self.assertTrue(regex["selected"])
        self.assertEqual(
            [(m["kind"], m["ordinal"], m["fieldPath"]) for m in regex["includeMatches"]],
            [("regex", 1, "include[1]")],
        )
        self.assertFalse(other["selected"])
        self.assertEqual(other["includeMatches"], [])

    def test_explain_exclude_veto_and_candidate_order(self):
        result = self.run_explain(
            {
                "include": [{"regex": "^suite/"}],
                "exclude": ["suite/skip", {"regex": "blocked$"}],
                "maxResults": 2,
            },
            ["suite/ok", "suite/skip", "suite/blocked", "outside", "suite/ok"],
        )

        self.assertEqual(result["candidateCount"], 5)
        self.assertEqual(result["selectedCount"], 2)
        self.assertEqual(result["omittedCount"], 3)
        self.assertTrue(result["truncated"])
        self.assertEqual([entry["candidate"] for entry in result["candidates"]], ["suite/ok", "suite/skip"])
        self.assertTrue(result["candidates"][0]["selected"])
        vetoed = result["candidates"][1]
        self.assertFalse(vetoed["selected"])
        self.assertEqual(vetoed["excludeMatches"][0]["fieldPath"], "exclude[0]")
        self.assertEqual(vetoed["excludeMatches"][0]["kind"], "literal")

    def test_tests_selection_uses_priority(self):
        completed = self.run_pattern(
            "tests",
            {
                "cases": [
                    {"name": "unit", "path": "tests/unit/a.cpp", "kind": "unit"},
                    {"name": "integration", "path": "tests/integration/b.cpp", "kind": "integration"},
                ],
                "rules": [
                    {"pattern": {"regex": "^tests/"}, "selection": "broad", "priority": 1},
                    {"pattern": "tests/unit/a.cpp", "selection": "unit-specific", "priority": 10},
                ],
            },
        )
        self.assertEqual(completed.returncode, 0, completed.stderr)
        result = json.loads(completed.stdout)
        self.assertIsInstance(result, (dict, list))
        serialized = json.dumps(result, sort_keys=True)
        self.assertIn("unit-specific", serialized)
        self.assertIn("broad", serialized)
        # The higher-priority exact rule must be the selected rule for the unit case.
        unit = next(item for item in result if item.get("name") == "unit") if isinstance(result, list) else result["unit"]
        self.assertIn("unit-specific", json.dumps(unit))

    def test_diagnostics_selection_returns_matching_rule(self):
        completed = self.run_pattern(
            "diagnostics",
            {
                "records": [
                    {"id": "low", "code": "E001", "path": "src/a.cpp"},
                    {"id": "high", "code": "E002", "path": "src/b.cpp"},
                ],
                "rules": [
                    {"pattern": {"regex": "^E"}, "selection": "fallback", "priority": 1},
                    {"pattern": "E002", "selection": "specific", "priority": 20},
                ],
            },
        )
        self.assertEqual(completed.returncode, 0, completed.stderr)
        result = json.loads(completed.stdout)
        self.assertIsInstance(result, (dict, list))
        serialized = json.dumps(result, sort_keys=True)
        self.assertIn("fallback", serialized)
        self.assertIn("specific", serialized)
        high = next(item for item in result if item.get("id") == "high") if isinstance(result, list) else result["high"]
        self.assertIn("specific", json.dumps(high))

    def test_invalid_pattern_reports_typed_field_and_location(self):
        # Invalid regex patterns are expected to surface as structured diagnostics.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            input_path = root / "input.json"
            input_path.write_text(
                json.dumps(
                    {
                        "specification": {"include": [{"regex": "("}]},
                        "candidates": ["anything"],
                    }
                ),
                encoding="utf-8",
            )
            completed = subprocess.run(
                [self.cx, "project", "patterns", "explain", "--root", str(root), "--from", str(input_path)],
                cwd=root,
                text=True,
                capture_output=True,
                check=False,
            )

        self.assertNotEqual(completed.returncode, 0)
        # The command's failure envelope is structured JSON on stderr or stdout.
        diagnostic = None
        for stream in (completed.stderr, completed.stdout):
            try:
                parsed = json.loads(stream)
            except (json.JSONDecodeError, TypeError):
                continue
            if isinstance(parsed, dict):
                diagnostic = parsed
                break
        self.assertIsNotNone(diagnostic, "expected structured JSON diagnostic")
        self.assertEqual(diagnostic.get("code"), "invalid-config-pattern")
        self.assertEqual(diagnostic.get("field"), "include[0]")
        self.assertEqual(diagnostic.get("phase"), "parse")
        self.assertEqual(diagnostic.get("provenance"), "config-pattern")
        self.assertEqual(diagnostic.get("location", {}).get("field"), "include[0]")
        self.assertIn("regex_error", diagnostic)
        self.assertIsInstance(diagnostic["regex_error"], str)


if __name__ == "__main__":
    # unittest.main is called here rather than in setUpClass so discovery also works.
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    args, unittest_args = parser.parse_known_args()
    PatternsCliTests.cx = args.cx
    unittest.main(argv=[__file__, *unittest_args])
