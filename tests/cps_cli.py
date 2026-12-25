#!/usr/bin/env python3
"""CLI integration tests for the local CPS commands.

Run with: python tests/cps_cli.py --cx PATH_TO_CX
"""
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


class CpsCliTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Consume the tool-specific option before unittest parses its arguments.
        import argparse

        parser = argparse.ArgumentParser(add_help=False)
        parser.add_argument("--cx", required=True, help="path to the cx executable")
        args, unittest_args = parser.parse_known_args()
        cls.cx = str(Path(args.cx).resolve())
        unittest.main_args = unittest_args

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.prefix = self.root / "install"
        self.cps_dir = self.prefix / "cps"
        self.cps_dir.mkdir(parents=True)
        self.foo_file = self.cps_dir / "Foo.cps"
        self.bar_file = self.cps_dir / "Bar.cps"

        bar = {
            "cps_version": "0.15",
            "cps_path": "@prefix@/cps",
            "name": "Bar",
            "version": "1.2.0",
            "compat_version": "1.0.0",
            "configurations": {"Debug": {"location": "@prefix@/lib"}},
            "components": {
                "core": {
                    "type": "interface",
                    "configurations": {"Debug": {"location": "@prefix@/lib"}},
                }
            },
        }
        foo = {
            "cps_version": "0.15",
            "cps_path": "@prefix@/cps",
            "name": "Foo",
            "version": "2.0.0",
            "compat_version": "2.0.0",
            "requires": {"Bar": ">=1.0.0"},
            "configurations": {"Debug": {"location": "@prefix@/lib"}},
            "components": {
                "core": {
                    "type": "interface",
                    "requires": ["Bar:core"],
                    "definitions": {"*": {"NAME": "1"}},
                    "configurations": {"Debug": {"location": "@prefix@/lib"}},
                }
            },
        }
        self.bar_file.write_text(json.dumps(bar), encoding="utf-8")
        self.foo_file.write_text(json.dumps(foo), encoding="utf-8")

    def run_cx(self, *args):
        completed = subprocess.run(
            [self.cx, "interop", "cps", *map(str, args)],
            cwd=self.root,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        return json.loads(completed.stdout)

    def test_inspect_expands_relocatable_prefix(self):
        result = self.run_cx("inspect", "--from", self.foo_file)
        self.assertEqual(result["name"], "Foo")
        self.assertEqual(Path(result["prefix"]).resolve(), self.prefix.resolve())

    def test_resolve_reports_selected_components_usage_and_native_arguments(self):
        result = self.run_cx(
            "resolve",
            "--from", self.foo_file,
            "--file", self.bar_file,
            "--component", "Foo:core",
            "--configuration", "Debug",
            "--backend", "gnu",
        )
        self.assertEqual(result["format"], "cx-cps-resolution/1")
        selected = result["selected"]
        self.assertTrue(any(item.get("package") == "Foo" and item.get("component") == "core" for item in selected))
        self.assertTrue(any(item.get("package") == "Bar" and item.get("component") == "core" for item in selected))
        usage = result["usage"]
        self.assertTrue(any("NAME=1" in item for item in usage["definitions"]))
        native = result["native"]
        self.assertIsInstance(native, dict)
        self.assertTrue(any(isinstance(value, list) for value in native.values()))

    def test_export_accepts_relocatable_package_description(self):
        description_file = self.root / "description.json"
        description = {
            "cps_version": "0.15",
            "cps_path": "@prefix@/cps",
            "name": "Exported",
            "version": "1.0.0",
            "compat_version": "1.0.0",
            "prefix": str(self.prefix),
            "components": {
                "core": {
                    "type": "interface",
                    "configurations": {"Debug": {"location": "@prefix@/lib"}},
                }
            },
        }
        description_file.write_text(json.dumps(description), encoding="utf-8")
        result = self.run_cx("export", "--from", description_file)
        self.assertEqual(result["cps_version"], "0.15")
        self.assertEqual(result["cps_path"], "@prefix@/cps")
        self.assertIn("core", result["components"])


if __name__ == "__main__":
    unittest.main(argv=[__file__, *getattr(unittest, "main_args", [])])
