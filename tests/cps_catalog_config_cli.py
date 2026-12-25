#!/usr/bin/env python3
"""Actual local configured CPS catalog and metadata-only usage CLI contract."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class ConfiguredCatalog(unittest.TestCase):
    cx: Path

    def test_catalog_and_usage_agree_on_configuration(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-catalog-config-") as temporary:
            root = Path(temporary)
            descriptor = root / "cps" / "Configured.cps"
            descriptor.parent.mkdir()
            declared = {
                "cps_version": "0.15", "name": "Configured",
                "version": "1.2.0", "cps_path": "@prefix@/cps",
                "configurations": ["Debug", "Release"],
                "default_components": ["core"],
                "components": {
                    "core": {
                        "type": "interface", "requires": [":base"],
                        "dependencies": ["shared"],
                        "configurations": {
                            "Debug": {"requires": [":debug"], "includes": ["@prefix@/debug"],
                                      "definitions": {"*": {"MODE": "1"}}},
                            "Release": {"requires": [], "dependencies": ["release"],
                                        "includes": ["@prefix@/release"],
                                        "definitions": {"*": {"MODE": "2"}}}
                        }
                    }
                }
            }
            descriptor.write_text(json.dumps(declared), encoding="utf-8")
            platform = root / "platform.json"
            platform.write_text(json.dumps({"kernel": "linux", "isa": "x86_64"}), encoding="utf-8")
            common = ("--from", str(descriptor), "--platform", str(platform),
                      "--registry", "local-only", "--snapshot", "config-fixture")
            def call(operation, *args, success=True):
                completed = subprocess.run([str(self.cx), "interop", "cps", operation, *common, *args],
                    cwd=root, capture_output=True, text=True, timeout=30)
                if not success:
                    self.assertNotEqual(completed.returncode, 0, completed.stdout)
                    return completed
                self.assertEqual(completed.returncode, 0, completed.stderr)
                return json.loads(completed.stdout)
            catalog = call("catalog")
            self.assertEqual(len(catalog), 2)
            by_config = {item["variant"]["configuration"]: item for item in catalog}
            self.assertEqual(set(by_config), {"Debug", "Release"})
            self.assertNotEqual(by_config["Debug"]["id"], by_config["Release"]["id"])
            self.assertEqual(by_config["Debug"]["dependencies"], [":debug", "shared"])
            self.assertEqual(by_config["Release"]["dependencies"], ["release"])
            for config, folder, mode in (("Debug", "debug", "1"), ("Release", "release", "2")):
                record = by_config[config]
                self.assertEqual(record["variant"]["component_data"], record["metadata"]["registry_package"]["component"]["attributes"])
                self.assertEqual(record["variant"]["cps"]["components"]["core"], declared["components"]["core"])
                self.assertFalse(record["variant"]["material_declaration"])
                self.assertEqual(record["variant"]["declaration_kind"], "metadata-only")
                usage = call("catalog-usage", "--name", "Configured", "--component", "core", "--configuration", config)
                self.assertEqual(usage["format"], "cx-cps-catalog-usage/1")
                self.assertFalse(usage["consumptionAllowed"])
                selected, = usage["records"]
                self.assertEqual(selected["id"], record["id"])
                self.assertEqual(selected["material"], {"available": False, "kind": "metadata-only"})
                component, = selected["components"]
                self.assertEqual(component["configuration"], config)
                self.assertEqual(component["usage"]["includes"], [str(root / folder)])
                self.assertEqual(component["usage"]["definitions"], ["MODE=" + mode])
            failure = call("catalog-usage", "--name", "Configured", "--component", "core",
                           "--configuration", "Missing", success=False)
            self.assertIn("no explicit CPS catalog component/configuration matched", failure.stdout + failure.stderr)
            self.assertFalse((root / "debug").exists())
            self.assertFalse((root / "release").exists())

    def test_catalog_usage_applies_local_condition_context(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-catalog-conditions-") as temporary:
            root = Path(temporary)
            descriptor = root / "cps" / "Conditional.cps"
            descriptor.parent.mkdir()
            component = {
                "type": "interface",
                "definitions": {"*": {"BASE": None}},
                "includes": ["@prefix@/base"],
                "x_cx_conditional_usage": [
                    {"when": {"configuration": "Debug", "platform": {"kernel": "linux"}},
                     "usage": {"includes": ["@prefix@/debug_linux"],
                               "definitions": {"*": {"DEBUG_LINUX": None}}}},
                    {"when": {"language": "c"},
                     "usage": {"compile_flags": ["-DLOCAL_C"]}}
                ]
            }
            declared = {"cps_version": "0.15", "name": "Conditional", "version": "1.0",
                        "cps_path": "@prefix@/cps", "configurations": ["Debug", "Release"],
                        "default_components": ["core"], "components": {"core": component}}
            descriptor.write_text(json.dumps(declared), encoding="utf-8")
            platform = root / "platform.json"

            def usage(config, language, target, success=True):
                platform.write_text(json.dumps(target), encoding="utf-8")
                command = [str(self.cx), "interop", "cps", "catalog-usage", "--from", str(descriptor),
                           "--platform", str(platform), "--registry", "local-only",
                           "--snapshot", "condition-fixture", "--component", "core",
                           "--configuration", config, "--language", language]
                completed = subprocess.run(command, cwd=root, capture_output=True,
                                           text=True, timeout=30)
                if not success:
                    self.assertNotEqual(completed.returncode, 0, completed.stdout)
                    return completed.stdout + completed.stderr
                self.assertEqual(completed.returncode, 0, completed.stderr)
                report = json.loads(completed.stdout)
                self.assertEqual(report["format"], "cx-cps-catalog-usage/1")
                self.assertFalse(report["consumptionAllowed"])
                row, = report["records"]
                self.assertEqual(row["material"], {"available": False, "kind": "metadata-only"})
                result, = row["components"]
                self.assertEqual(result["configuration"], config)
                return result["usage"]

            linux = {"kernel": "linux", "isa": "x86_64"}
            debug = usage("Debug", "cpp", linux)
            self.assertEqual(debug["includes"], [str(root / "base"), str(root / "debug_linux")])
            self.assertEqual(debug["definitions"], ["BASE", "DEBUG_LINUX"])
            release = usage("Release", "cpp", linux)
            self.assertEqual(release["includes"], [str(root / "base")])
            self.assertEqual(release["definitions"], ["BASE"])
            other = usage("Debug", "cpp", {"kernel": "windows", "isa": "x86_64"})
            self.assertEqual(other["definitions"], ["BASE"])
            self.assertEqual(other["includes"], [str(root / "base")])
            c_usage = usage("Debug", "c", linux)
            self.assertEqual(c_usage["compile_flags"], ["-DLOCAL_C"])
            self.assertEqual(c_usage["definitions"], ["BASE", "DEBUG_LINUX"])
            missing = usage("Debug", "cpp", {"isa": "x86_64"}, success=False)
            self.assertIn("platform.target_missing", missing)
            component["x_cx_conditional_usage"][1]["usage"]["type"] = "archive"
            descriptor.write_text(json.dumps(declared), encoding="utf-8")
            malformed = usage("Release", "cpp", linux, success=False)
            self.assertIn("cps-conditional", malformed)
            self.assertFalse((root / "base").exists())
            self.assertFalse((root / "debug_linux").exists())

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options = parser.parse_args()
    ConfiguredCatalog.cx = options.cx.resolve()
    unittest.main(argv=[__file__], verbosity=2)
