// SPDX-License-Identifier: Apache-2.0
"""Fixed MSVC manifest import graph cases. Only planning/compdb/dry-run paths.

The .ixx files in this fixture model dependency shape for plan assertions;
no test in this file invokes cl.exe or claims these files are the real STL.
"""
import argparse
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

CX = None
FIXTURES = Path(__file__).parent / "fixtures"


class MsvcProjectImports(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_msvc_imports_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name)
        shutil.copytree(FIXTURES / "msvc_imports", self.root, dirs_exist_ok=True)
        self.descriptor = json.loads((FIXTURES / "msvc/project.json").read_text(encoding="utf-8"))["descriptor"]
        self.manifest = {"name": "import-fixture", "cpp": 20, "safety": {"mode": "legacy"},
            "toolchain": {"compiler": "msvc"}, "native": {"kind": "app", "modules": True,
            "sources": ["header_main.cpp"], "common": {"includes": ["headers"]},
            "msvc": {"headerUnits": [
                {"name": "value", "kind": "quote", "header": "headers/value.hpp", "imports": ["base"]},
                {"name": "base", "kind": "quote", "header": "headers/base.hpp"}]}}}

    def call(self, operation="plan", extra=()):
        source = self.root / "request.json"
        source.write_text(json.dumps({"descriptor": self.descriptor, "manifest": self.manifest}), encoding="utf-8")
        completed = subprocess.run([str(CX), "msvc", operation, "--root", str(self.root), "--from", str(source), "--json", *extra],
                                   cwd=self.root, capture_output=True, encoding="utf-8", text=True, timeout=30)
        return completed, json.loads(completed.stdout)

    def plan(self):
        completed, plan = self.call()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertEqual(plan["execution"], "not-started")
        return plan

    def named(self, plan, basename):
        return next(action for action in plan["actions"] if action.get("metadata", {}).get("source", "").replace("\\", "/").endswith("/" + basename))

    def standard_library(self):
        self.manifest["cpp"] = 23
        self.manifest["native"]["sources"] = ["std_main.cpp"]
        self.manifest["native"]["msvc"] = {"standardLibrary": {"moduleSourceDirectory": "toolchain/modules",
            "stdIxx": "toolchain/modules/std.ixx", "stdCompatIxx": "toolchain/modules/std.compat.ixx"}}

    def test_header_units_are_actual_compile_ifc_object_and_link_actions(self):
        plan = self.plan()
        base, value, main = [self.named(plan, source) for source in ("base.hpp", "value.hpp", "header_main.cpp")]
        self.assertLess(plan["actions"].index(base), plan["actions"].index(value))
        self.assertLess(plan["actions"].index(value), plan["actions"].index(main))
        for action in (base, value):
            self.assertEqual(action["format"], "cx-msvc-action/1")
            self.assertIn("/exportHeader", action["arguments"])
            self.assertTrue(any(output.endswith(".ifc") for output in action["outputs"]))
            self.assertTrue(any(output.endswith(".obj") for output in action["outputs"]))
            self.assertIn(action["metadata"]["object"], plan["actions"][-1]["inputs"])
        self.assertIn("/headerUnit:quote", main["arguments"])
        self.assertEqual(len(main["metadata"]["module"]["headerUnits"]), 2)
        self.assertFalse((self.root / ".cx").exists())

    def test_check_compiles_ifc_prerequisites_then_checks_consumer(self):
        completed, plan = self.call("check", ("--dry-run",))
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertEqual(plan["mode"], "syntax-only")
        self.assertEqual(self.named(plan, "base.hpp")["kind"], "compile")
        self.assertTrue(self.named(plan, "value.hpp")["metadata"]["modulePrerequisite"])
        self.assertEqual(self.named(plan, "header_main.cpp")["kind"], "syntax-check")
        self.assertFalse(any(action["kind"] in ("link", "archive") for action in plan["actions"]))

    def test_standard_modules_produce_and_reference_both_materials(self):
        self.standard_library()
        plan = self.plan()
        std, compat, main = [self.named(plan, source) for source in ("std.ixx", "std.compat.ixx", "std_main.cpp")]
        self.assertLess(plan["actions"].index(std), plan["actions"].index(compat))
        self.assertLess(plan["actions"].index(compat), plan["actions"].index(main))
        for action in (std, compat, main):
            self.assertIn("/std:c++latest", action["arguments"])
            self.assertEqual(action["metadata"]["abi"]["runtime"], "MDd")
        self.assertEqual(set(main["metadata"]["module"]["references"]), {"std", "std.compat"})
        self.assertIn(std["metadata"]["object"], plan["actions"][-1]["inputs"])
        self.assertIn(compat["metadata"]["object"], plan["actions"][-1]["inputs"])

    def test_preview_mode_is_explicit_and_requires_existing_capability(self):
        self.standard_library()
        self.manifest["native"]["msvc"]["standardLibrary"]["standard"] = 23
        self.descriptor.setdefault("capabilities", {})["cxx23Preview"] = False
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("preview is unavailable", report["error"]["message"])
        self.descriptor["capabilities"]["cxx23Preview"] = True
        self.assertIn("/std:c++23preview", self.named(self.plan(), "std_main.cpp")["arguments"])

    def test_generated_source_defers_the_whole_import_graph(self):
        self.manifest["native"]["generators"] = {"actions": [{"id": "source", "program": "not-launched.exe", "arguments": [],
            "directory": ".", "inputs": [], "outputs": ["header_main.cpp"], "dependsOn": [], "environment": {}}]}
        plan = self.plan()
        self.assertEqual(plan["planning"], "awaiting-generated-module-sources")
        self.assertEqual(plan["actions"], [])

    def test_compilation_database_carries_real_header_and_std_commands(self):
        completed, database = self.call("compdb")
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        files = [entry["file"].replace("\\", "/") for entry in database["commands"]]
        self.assertTrue(any(file.endswith("/headers/base.hpp") for file in files))
        self.assertTrue(any(file.endswith("/headers/value.hpp") for file in files))
        header = next(entry for entry in database["commands"] if entry["file"].replace("\\", "/").endswith("/headers/value.hpp"))
        self.assertEqual(header["arguments"][0], self.descriptor["tools"]["cl"])
        self.assertIn("/exportHeader", header["arguments"])
        self.standard_library()
        completed, database = self.call("compdb")
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        standard = next(entry for entry in database["commands"] if entry["file"].replace("\\", "/").endswith("/std.ixx"))
        self.assertIn("/std:c++latest", standard["arguments"])

    def test_undeclared_import_keeps_source_byte_position(self):
        self.manifest["native"]["msvc"]["headerUnits"] = []
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_header_units")
        self.assertIn("header_main.cpp: byte 0", report["error"]["message"].replace("\\", "/"))

    def test_angle_header_requires_explicit_physical_material(self):
        self.manifest["native"]["msvc"]["headerUnits"][0].update(kind="angle", header="value")
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("physical path", report["error"]["message"])

    def test_missing_dependency_and_cycle_are_declaration_errors(self):
        self.manifest["native"]["msvc"]["headerUnits"][0]["imports"] = ["missing"]
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("missing unit", report["error"]["message"])
        self.manifest["native"]["msvc"]["headerUnits"][0]["imports"] = ["base"]
        self.manifest["native"]["msvc"]["headerUnits"][1]["imports"] = ["value"]
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("cycle", report["error"]["message"])

    def test_strict_and_cpp29_refusals_are_preserved(self):
        self.standard_library()
        self.manifest["safety"]["mode"] = "strict"
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_strict")
        self.manifest["safety"]["mode"] = "legacy"
        self.manifest["cpp"] = 29
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_language")

    def test_conflicting_modes_and_mixed_header_std_imports_are_explicit(self):
        self.standard_library()
        self.manifest["native"]["msvc"].update(moduleStandard=23)
        self.manifest["native"]["msvc"]["standardLibrary"]["standard"] = "latest"
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_modules_standard")
        self.manifest["native"]["msvc"].pop("moduleStandard")
        self.manifest["native"]["msvc"]["headerUnits"] = [{"name": "base", "kind": "quote", "header": "headers/base.hpp"}]
        (self.root / "std_main.cpp").write_text('import std;\nimport "headers/base.hpp";\nint main(){return 0;}\n', encoding="utf-8")
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("does not mix", report["error"]["message"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, remaining = parser.parse_known_args()
    CX = args.cx.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
