#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""MSVC manifest-stage unit source with an explicit, non-discovered descriptor.

Usage: python tests/msvc_project_stages.py --cx /absolute/path/to/cx
Positive cases use plan/run-plan. Permission and failed-generator cases stop
before compiler launch; no case invokes an MSVC compiler or links a project.
"""
import argparse
import copy
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

FIXTURES = Path(__file__).parent / "fixtures"
CX = None


class MsvcProjectStages(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_msvc_stages_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name) / "project"
        shutil.copytree(FIXTURES / "msvc_stages", self.root)
        self.descriptor = json.loads((FIXTURES / "msvc/project.json").read_text(encoding="utf-8"))["descriptor"]
        self.manifest = {"name": "stage-fixture", "cpp": 20, "safety": {"mode": "legacy"},
                         "toolchain": {"compiler": "msvc"}, "native": {"kind": "app", "modules": True,
                         "sources": ["modules/main.cpp", "modules/implementation.cpp", "modules/primary.ixx", "modules/detail.cppm"]}}

    def call(self, operation="plan", request=None, extra=()):
        payload = {"descriptor": self.descriptor, "manifest": self.manifest} if request is None else request
        source = self.root / "request.json"
        source.write_text(json.dumps(payload), encoding="utf-8")
        result = subprocess.run([str(CX), "backend", "msvc", operation, "--root", str(self.root), "--from", str(source), "--json", *extra],
                                cwd=self.root, text=True, encoding="utf-8", capture_output=True, timeout=30)
        try:
            value = json.loads(result.stdout)
        except json.JSONDecodeError:
            self.fail("MSVC stage command did not emit one JSON document: " + result.stdout + result.stderr)
        return result, value

    def plan(self, request=None):
        result, value = self.call(request=request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(value["execution"], "not-started")
        return value

    def error(self, code, fragment, request=None):
        result, value = self.call(request=request)
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertEqual(value["error"]["code"], code)
        self.assertIn(fragment, value["error"]["message"])

    def named(self, plan, basename):
        return next(action for action in plan["actions"] if action.get("metadata", {}).get("source", "").replace("\\", "/").endswith("/" + basename))

    def pch(self):
        self.manifest["native"] = {"kind": "static", "sources": ["pch/one.cpp", "pch/two.cpp"],
                                   "precompile": {"headers": ["pch/common.hpp", "<vector>"]}}

    def generated(self):
        self.manifest["native"]["sources"] = ["generated/math.ixx", "modules/main.cpp"]
        self.manifest["native"]["generators"] = {"actions": [{"id": "module", "program": sys.executable,
            "arguments": ["generate.py", "--output", "generated/math.ixx"], "directory": ".",
            "inputs": ["generate.py"], "outputs": ["generated/math.ixx"], "dependsOn": [], "environment": {}}]}

    def test_primary_partition_and_consumers_have_actual_ifc_order(self):
        plan = self.plan()
        primary, detail = self.named(plan, "primary.ixx"), self.named(plan, "detail.cppm")
        implementation, main = self.named(plan, "implementation.cpp"), self.named(plan, "main.cpp")
        self.assertLess(plan["actions"].index(detail), plan["actions"].index(primary))
        self.assertLess(plan["actions"].index(primary), plan["actions"].index(implementation))
        self.assertLess(plan["actions"].index(primary), plan["actions"].index(main))
        self.assertIn("/interface", detail["arguments"])
        self.assertNotIn("/internalPartition", detail["arguments"])
        self.assertTrue(any("math=" in argument and argument.endswith("math.ifc") for argument in main["arguments"]))
        self.assertTrue(any("math=" in argument for argument in implementation["arguments"]))
        self.assertFalse(any(output.endswith(".ifc") for output in implementation["outputs"]))
        self.assertFalse((self.root / ".cx").exists())

    def test_internal_partition_does_not_form_a_false_primary_cycle(self):
        (self.root / "modules/detail.cppm").write_text("module math:detail;\nint detail_value(){return 42;}\n", encoding="utf-8")
        (self.root / "modules/primary.ixx").write_text("export module math;\nimport :detail;\nexport int answer(){return detail_value();}\n", encoding="utf-8")
        detail = self.named(self.plan(), "detail.cppm")
        self.assertIn("/internalPartition", detail["arguments"])
        self.assertTrue(any(output.endswith("math+detail.ifc") for output in detail["outputs"]))

    def test_multiple_implementation_units_can_share_one_primary_name(self):
        (self.root / "modules/other.cpp").write_text("module math;\nint other(){return answer();}\n", encoding="utf-8")
        self.manifest["native"]["sources"].append("modules/other.cpp")
        plan = self.plan()
        self.assertIn("/reference", self.named(plan, "other.cpp")["arguments"])
        self.assertEqual(len([action for action in plan["actions"] if action["kind"] == "compile"]), 5)

    def test_private_fragment_does_not_replace_the_primary_module_identity(self):
        self.manifest["native"]["sources"] = ["modules/primary.ixx", "modules/main.cpp"]
        (self.root / "modules/primary.ixx").write_text("export module math;\nexport int answer(){return 42;}\nmodule :private;\nint hidden(){return 0;}\n", encoding="utf-8")
        action = self.named(self.plan(), "primary.ixx")
        self.assertEqual(action["metadata"]["moduleName"], "math")
        self.assertTrue(action["metadata"]["moduleScan"]["privateModuleFragment"])

    def test_workspace_dependency_exports_ifc_before_app_consumer(self):
        abi = {"family": "msvc", "target": "x64", "toolsetVersion": "14.40.33807", "sdkVersion": "10.0.22621.0", "runtime": "MDd", "configuration": "dev"}
        module = {"directory": ".", "runtime": "MDd", "configuration": "dev", "standard": 20, "units": [
            {"id": "detail", "name": "math:detail", "interface": True, "source": "modules/detail.cppm", "object": "out/detail.obj", "imports": []},
            {"id": "primary", "name": "math", "interface": True, "source": "modules/primary.ixx", "object": "out/math.obj", "imports": ["math:detail"]}]}
        consumer = {"directory": ".", "runtime": "MDd", "configuration": "dev", "standard": 20, "units": [
            {"id": "main", "name": "", "source": "modules/main.cpp", "object": "out/main.obj", "imports": ["math"]}]}
        request = {"descriptor": self.descriptor, "graph": {"format": "cx-msvc-native-project/1", "directory": ".", "entry": "app", "packages": [
            {"id": "app", "dependencies": ["mathlib"], "abi": abi, "modules": consumer, "target": {"kind": "app", "output": "out/app.exe"}},
            {"id": "mathlib", "dependencies": [], "abi": abi, "modules": module, "target": {"kind": "static", "output": "out/math.lib"}}]}}
        plan = self.plan(request)
        self.assertEqual(plan["graph"]["packages"], ["mathlib", "app"])
        self.assertTrue(any(argument.startswith("math=") for argument in self.named(plan, "main.cpp")["arguments"]))
        self.assertIn((self.root / "out/math.lib").as_posix(), plan["actions"][-1]["inputs"])

    def test_module_check_builds_only_required_ifcs_then_checks_consumers(self):
        request = {"descriptor": self.descriptor, "manifest": self.manifest, "mode": "syntax-only"}
        plan = self.plan(request)
        self.assertEqual(plan["mode"], "syntax-only")
        for basename in ("detail.cppm", "primary.ixx"):
            action = self.named(plan, basename)
            self.assertTrue(action["metadata"]["modulePrerequisite"])
            self.assertTrue(any(output.endswith(".ifc") for output in action["outputs"]))
        for basename in ("main.cpp", "implementation.cpp"):
            action = self.named(plan, basename)
            self.assertEqual(action["kind"], "syntax-check")
            self.assertEqual(action["outputs"], [])
            self.assertIn("/Zs", action["arguments"])
        self.assertFalse(any(action["kind"] == "link" for action in plan["actions"]))

    def test_header_import_requires_explicit_material_and_keeps_source_offset(self):
        (self.root / "modules/main.cpp").write_text("import <vector>;\nint main(){}\n", encoding="utf-8")
        self.error("msvc_header_units", "byte 0")

    def test_unprovided_standard_module_is_not_implicitly_built(self):
        self.manifest["native"]["sources"] = ["modules/main.cpp"]
        (self.root / "modules/main.cpp").write_text("import std;\nint main(){}\n", encoding="utf-8")
        self.error("msvc_modules_missing_import", "byte 0")
        abi = {"family": "msvc", "target": "x64", "toolsetVersion": "14.40.33807", "sdkVersion": "10.0.22621.0",
               "runtime": "MDd", "configuration": "dev", "standard": 20}
        self.manifest["native"]["msvc"] = {"externalModules": [{"name": "std", "ifc": "materials/std.ifc", "abi": abi}]}
        self.assertTrue(any(argument.startswith("std=") for argument in self.named(self.plan(), "main.cpp")["arguments"]))
        abi["standard"] = 23
        self.error("msvc_modules_external_abi", "standard")

    def test_module_cycle_and_foreign_partition_are_refused(self):
        (self.root / "modules/detail.cppm").write_text("export module math:detail;\nimport math;\n", encoding="utf-8")
        self.error("msvc_modules_cycle", "cycle")
        (self.root / "modules/detail.cppm").write_text("export module math:detail;\n", encoding="utf-8")
        (self.root / "modules/main.cpp").write_text("import math:detail;\nint main(){}\n", encoding="utf-8")
        self.error("msvc_modules_invalid_import", "owning module")

    def test_pch_creator_precedes_consumers_and_has_owned_materializations(self):
        self.pch()
        plan = self.plan()
        compiles = [action for action in plan["actions"] if action["kind"] == "compile"]
        self.assertEqual(len(compiles), 3)
        self.assertEqual(compiles[0]["metadata"]["pch"]["mode"], "create")
        for action in compiles[1:]:
            self.assertEqual(action["metadata"]["pch"]["mode"], "use")
            self.assertIn(compiles[0]["metadata"]["pch"]["path"], action["inputs"])
            self.assertIn("/Z7", action["arguments"])
            self.assertFalse(any(output.endswith(".pdb") for output in action["outputs"]))
        self.assertEqual(len(plan["materializations"]), 2)
        self.assertIn("#include <vector>", plan["materializations"][0]["text"])
        self.assertFalse((self.root / ".cx").exists())

    def test_pch_groups_respect_per_file_compile_identity(self):
        self.pch()
        self.manifest["native"]["perFile"] = {"pch/one.cpp": {"defines": ["FIRST=1"]}, "pch/two.cpp": {"defines": ["SECOND=1"]}}
        plan = self.plan()
        creators = [action for action in plan["actions"] if action.get("metadata", {}).get("pch", {}).get("mode") == "create"]
        self.assertEqual(len(creators), 2)
        self.assertNotEqual(creators[0]["metadata"]["pch"]["path"], creators[1]["metadata"]["pch"]["path"])

    def test_pch_check_uses_textual_prefix_without_pch_outputs(self):
        self.pch()
        plan = self.plan({"descriptor": self.descriptor, "manifest": self.manifest, "mode": "syntax-only"})
        self.assertEqual(len(plan["actions"]), 2)
        for action in plan["actions"]:
            self.assertEqual(action["kind"], "syntax-check")
            self.assertEqual(action["outputs"], [])
            self.assertTrue(any(argument.startswith("/FI") for argument in action["arguments"]))
            self.assertFalse(any(argument.startswith(("/Yc", "/Yu")) for argument in action["arguments"]))

    def test_generated_modules_defer_scan_until_runner_completion(self):
        self.generated()
        plan = self.plan()
        self.assertTrue(plan["deferredModules"])
        self.assertEqual(plan["planning"], "awaiting-generated-module-sources")
        self.assertEqual(plan["actions"], [])
        self.assertEqual(plan["generators"]["actions"][0]["id"], "app:module")
        self.assertEqual(plan["phases"][0]["kind"], "generators")
        self.assertFalse((self.root / "generated/math.ixx").exists())

    def test_generator_permission_is_checked_before_compiler_or_host_execution(self):
        self.generated()
        result, report = self.call("build")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(report["error"]["code"], "tools-not-allowed")
        self.assertFalse((self.root / "generated/math.ixx").exists())
        self.assertFalse((self.root / ".cx").exists())

    @unittest.skipUnless(os.name == "nt", "MSVC execution phase is native Windows")
    def test_runner_failure_report_stops_before_module_scan_and_compiler(self):
        self.generated()
        self.manifest["native"]["generators"]["actions"][0]["arguments"].append("--omit-output")
        result, report = self.call("build", extra=("--allow-tools",))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(report["phase"], "generators")
        self.assertFalse(report["generators"]["ok"])
        self.assertEqual(report["actions"], [])
        self.assertFalse((self.root / "generated/math.ixx").exists())

    def test_material_libraries_and_runtime_directory_join_real_target(self):
        self.manifest["native"] = {"kind": "app", "sources": ["pch/one.cpp"], "msvc": {"materials": [{
            "name": "foreign", "kind": "shared", "linkLibrary": "materials/foreign.lib", "runtimeDll": "materials/foreign.dll",
            "includes": ["materials/include"], "libraryDirectories": ["materials"],
            "abi": {"family": "msvc", "target": "x64", "crt": "MDd", "toolsetVersion": "14.40.33807", "sdkVersion": "10.0.22621.0", "configuration": "dev"}}]}}
        plan = self.plan()
        self.assertIn((self.root / "materials/foreign.lib").as_posix(), plan["actions"][-1]["inputs"])
        self.assertIn("/I" + (self.root / "materials/include").as_posix(), plan["actions"][0]["arguments"])
        material = self.manifest["native"]["msvc"]["materials"][0]
        material["abi"]["crt"] = "MTd"
        self.error("msvc_material", "crt")

    def test_incremental_is_an_explicit_manifest_selection(self):
        self.pch()
        self.assertFalse(self.plan()["incremental"])
        self.manifest["native"]["msvc"] = {"incremental": True}
        self.assertTrue(self.plan()["incremental"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.absolute()
    unittest.main(argv=[sys.argv[0], *remaining])
