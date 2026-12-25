#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Normal MSVC source-only command cases. No compiler/linker is launched."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

CX = None


class MsvcTools(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_msvc_tools_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)

    def write(self, name, text):
        file = self.root / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text, encoding="utf-8")
        return file

    def call(self, operation, source):
        result = subprocess.run([str(CX), "backend", "msvc", operation, "--from", str(source), "--root", str(self.root)],
                                cwd=self.root, capture_output=True, text=True, encoding="utf-8", timeout=30)
        return result

    def test_response_import_is_ordered_nested_and_local(self):
        source = self.write("flags/main.rsp", '/W4 @../shared.rsp /DTAIL=1\n')
        self.write("shared.rsp", '/DUNICODE_NAME="local value"\n')
        result = self.call("response", source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["arguments"], ["/W4", "/DUNICODE_NAME=local value", "/DTAIL=1"])
        self.assertEqual(len(report["files"]), 2)
        self.assertEqual(report["format"], "cx-msvc-response-import/1")

    def test_resource_graph_keeps_nested_material_and_missing_reason(self):
        self.write("src/app.rc", '#include "parts.h"\nID_UNKNOWN RCDATA GENERATED_PATH\n')
        self.write("src/parts.h", 'ID_ICON ICON "../asset.ico"\n')
        self.write("asset.ico", "local fixture")
        request = self.write("resource.json", json.dumps({"source": "src/app.rc", "searchDirectories": []}))
        result = self.call("resource-dependencies", request)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertIn(str(self.root / "asset.ico").replace("\\", "/"), [item.replace("\\", "/") for item in report["inputs"]])
        self.assertEqual(len(report["files"]), 2)
        self.assertFalse(report["complete"])
        self.assertEqual(report["diagnostics"][0]["position"]["line"], 2)
        self.assertIn("unsupported", report["diagnostics"][0]["reason"])

    def test_compdb_expands_normal_unit_options_and_preserves_rsp_inputs(self):
        self.write("flags.rsp", "/W4 /Zc:__cplusplus\n")
        descriptor = {"format": "cx-msvc-toolchain/1", "family": "msvc", "target": "x64",
                      "tools": {"cl": "cl.exe", "link": "link.exe", "lib": "lib.exe"}, "environment": {}}
        request = self.write("request.json", json.dumps({"descriptor": descriptor,
            "units": [{"source": "main.cpp", "object": "out/main.obj", "standard": 20,
                       "options": ["@flags.rsp"]}]}))
        result = self.call("compdb", request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        command = json.loads(result.stdout)["commands"][0]
        self.assertIn("/W4", command["arguments"])
        self.assertIn("/Zc:__cplusplus", command["arguments"])
        self.assertNotIn("@flags.rsp", command["arguments"])

    def test_dependency_report_preserves_p1689_identities_and_unknown_fields(self):
        source = self.write("p1689.json", json.dumps({"version": 1, "revision": 0, "extension": {"local": True},
            "rules": [{"source-path": "main.cpp", "primary-output": "out/main.obj",
                       "requires": [{"logical-name": "math:detail", "compiled-module-path": "out/math-detail.ifc"}]}]}))
        result = self.call("dependency-report", source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["schema"], "p1689")
        self.assertEqual(report["records"][0]["requires"][0]["name"], "math:detail")
        self.assertEqual(report["extra"]["extension"], {"local": True})

    def test_plan_uses_an_explicit_dependency_report_for_module_edges(self):
        report = {"version": 1, "rules": [{"source-path": "consumer.cpp", "requires": [{"logical-name": "math"}]}]}
        self.write("consumer-deps.json", json.dumps(report))
        descriptor = {"format": "cx-msvc-toolchain/1", "family": "msvc", "target": "x64",
                      "toolsetVersion": "14.40", "sdkVersion": "10.0.22621",
                      "tools": {"cl": "cl.exe", "link": "link.exe", "lib": "lib.exe"}, "environment": {}}
        request = self.write("modules.json", json.dumps({"descriptor": descriptor, "modules": {
            "units": [{"id": "consumer", "source": "consumer.cpp", "object": "out/consumer.obj", "dependencyReport": "consumer-deps.json"},
                      {"id": "math", "name": "math", "interface": True, "source": "math.ixx", "object": "out/math.obj", "imports": []}]}}))
        result = self.call("plan", request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        actions = json.loads(result.stdout)["actions"]
        self.assertEqual(actions[0]["metadata"]["moduleName"], "math")
        self.assertEqual(actions[1]["metadata"]["moduleUnitId"], "consumer")
        self.assertIn("/reference", actions[1]["arguments"])


    def test_normal_link_actions_include_exp_pdb_and_post_link_manifest(self):
        descriptor = {"format": "cx-msvc-toolchain/1", "family": "msvc", "host": "x64", "target": "x64",
                      "tools": {"cl": "cl.exe", "link": "link.exe", "lib": "lib.exe", "mt": "mt.exe"}, "environment": {}}
        target = {"kind": "shared", "output": "out/owned.dll", "objects": ["out/owned.obj"],
                  "importLibrary": "out/owned.lib", "exp": "out/owned.exp", "debug": True,
                  "pdb": "out/owned.pdb", "exports": ["exported"],
                  "manifest": {"mode": "mt", "inputs": ["one.manifest", "two.manifest"], "generatedFile": "out/generated.manifest"}}
        source = self.write("link.json", json.dumps({"descriptor": descriptor, "target": target}))
        result = self.call("plan", source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        actions = json.loads(result.stdout)["actions"]
        self.assertEqual([row["kind"] for row in actions], ["link", "manifest"])
        outputs = {Path(value).name for value in actions[0]["outputs"]}
        self.assertTrue({"owned.dll", "owned.lib", "owned.exp", "owned.pdb"}.issubset(outputs))
        self.assertTrue(any(value.startswith("/IMPLIB:") for value in actions[0]["arguments"]))
        self.assertTrue(any(value.startswith("-outputresource:") and value.endswith(";#2") for value in actions[1]["arguments"]))
        descriptive = self.call("pdb-report", source)
        self.assertEqual(descriptive.returncode, 0, descriptive.stdout + descriptive.stderr)
        summary = json.loads(descriptive.stdout)
        self.assertFalse(summary["artifactsRead"])
        self.assertTrue(any(row["type"] == "program-pdb" and row["state"] == "declared" for row in summary["artifacts"]))

    def test_debug_plan_uses_normal_run_arguments_and_environment(self):
        descriptor = {"format": "cx-msvc-toolchain/1", "family": "msvc", "host": "x64", "target": "x64",
                      "tools": {"cl": "cl.exe", "link": "link.exe", "lib": "lib.exe"},
                      "environment": {"PATH": "declared-child-path"}}
        target = {"kind": "app", "output": "out/owned.exe", "objects": ["out/owned.obj"],
                  "arguments": ["configured argument"], "runtimeFiles": ["local/dep.dll"], "runtimeStage": {}}
        source = self.write("debug-launch.json", json.dumps({"descriptor": descriptor, "target": target}))
        result = self.call("debug-plan", source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        launch = json.loads(result.stdout)
        self.assertEqual(launch["arguments"], ["configured argument"])
        self.assertEqual(Path(launch["program"]), self.root / "out/owned.exe")
        self.assertEqual(launch["environment"]["PATH"], "declared-child-path")
        self.assertFalse(launch["launched"])
        self.assertFalse(launch["attachSupported"])
        self.assertEqual(Path(launch["runtimeStaging"]["directory"]), self.root / "out")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    selected, rest = parser.parse_known_args()
    CX = selected.cx.resolve()
    unittest.main(argv=[sys.argv[0], *rest])
