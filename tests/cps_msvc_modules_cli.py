"""Source-only CPS installed IFC planning cases through the real MSVC entry.

The copied .ifc files are inert planning fixtures, not compiled MSVC materials.
Only plan, check --dry-run and compdb are requested; no compiler is invoked.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import Sequence

FIXTURES = Path(__file__).parent / "fixtures" / "cps-msvc-modules"


class InstalledIfcCommands(unittest.TestCase):
    cx: str

    def setUp(self) -> None:
        self.arena = tempfile.TemporaryDirectory(prefix="cx CPS IFC plan ")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name) / "fixture with spaces"
        shutil.copytree(FIXTURES, self.root)
        self.project = self.root / "project"
        self.descriptor = json.loads((self.root / "toolchain.json").read_text(encoding="utf-8"))
        self.manifest = {"name": "cps-ifc-consumer", "cpp": 20, "toolchain": {"compiler": "msvc"},
            "safety": {"mode": "legacy"}, "native": {"kind": "app", "modules": True, "sources": ["main.cpp"]},
            "dependencies": {"demo": {"cps": "DemoModules",
                "descriptor": "../installed/lib/cps/DemoModules/DemoModules.cps",
                "components": ["core"], "configuration": "Debug"}}}

    def call(self, operation: str = "plan", *, success: bool = True) -> dict:
        request = self.project / "request.json"
        request.write_text(json.dumps({"descriptor": self.descriptor, "manifest": self.manifest}), encoding="utf-8")
        arguments = [self.cx, "backend", "msvc", operation, "--root", str(self.project), "--from", str(request), "--json"]
        if operation == "check":
            arguments.append("--dry-run")
        result = subprocess.run(arguments, cwd=self.project, text=True, encoding="utf-8",
            capture_output=True, check=False, timeout=15, shell=False)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertFalse((self.project / ".cx").exists(), "the selected plan/compdb entry must not compile artifacts")
        return report

    def importer(self, report: dict) -> dict:
        return next(action for action in report["actions"] if action["kind"] in ("compile", "syntax-check"))

    def paths(self, values: list[str]) -> list[str]:
        return [value.replace("\\", "/") for value in values]

    def metadata(self) -> tuple[Path, dict]:
        file = self.root / "installed/share/DemoModules/modules.json"
        return file, json.loads(file.read_text(encoding="utf-8"))

    def test_plan_and_check_consume_ifc_as_existing_reference_and_input(self) -> None:
        for operation in ("plan", "check"):
            report = self.call(operation)
            self.assertEqual(report["execution"], "not-started")
            action = self.importer(report)
            ifc = (self.root / "installed/lib/cxxmodules/demo.core.ifc").as_posix()
            metadata = (self.root / "installed/share/DemoModules/modules.json").as_posix()
            self.assertIn("/reference", action["arguments"])
            self.assertIn("demo.core=" + ifc, self.paths(action["arguments"]))
            self.assertIn(ifc, self.paths(action["inputs"]))
            self.assertIn(metadata, self.paths(action["inputs"]))
            self.assertFalse(any(output.endswith("demo.core.ifc") for output in action["outputs"]))
            self.assertEqual(action["kind"], "syntax-check" if operation == "check" else "compile")
            self.assertEqual(len(report["target"]["cpsModuleMaterials"]), 1)

    def test_compdb_contains_the_same_actual_reference_arguments(self) -> None:
        database = self.call("compdb")
        self.assertEqual(database["format"], "cx-msvc-compilation-database/1")
        self.assertEqual(len(database["commands"]), 1)
        arguments = database["commands"][0]["arguments"]
        self.assertIn("/reference", arguments)
        self.assertIn("demo.core=" + (self.root / "installed/lib/cxxmodules/demo.core.ifc").as_posix(), self.paths(arguments))

    def test_actual_identity_and_backend_configuration_mismatches_fail(self) -> None:
        file = self.root / "installed/lib/cps/DemoModules/DemoModules.cps"
        package = json.loads(file.read_text(encoding="utf-8"))
        package["components"]["core"]["configurations"]["Debug"]["cpp_module_metadata"]["identity"]["toolset"] = "different-toolset"
        file.write_text(json.dumps(package), encoding="utf-8")
        report = self.call(success=False)
        self.assertIn("incompatible", report["error"]["message"])

    def test_metadata_abi_transitive_imports_and_missing_material_are_explicit(self) -> None:
        file, original = self.metadata()
        for field, value, expected in (("imports", ["base"], "explicitly selected installed provider for base"),
                                       ("ifc", "@prefix@/lib/cxxmodules/missing.ifc", "absent")):
            document = json.loads(json.dumps(original))
            document["modules"][0][field] = value
            file.write_text(json.dumps(document), encoding="utf-8")
            self.assertIn(expected, self.call(success=False)["error"]["message"])
        document = json.loads(json.dumps(original))
        document["modules"][0]["abi"]["configuration"] = "release"
        file.write_text(json.dumps(document), encoding="utf-8")
        self.assertIn("configuration", self.call(success=False)["error"]["message"])

    def test_local_and_installed_module_providers_cannot_overwrite_each_other(self) -> None:
        self.manifest["native"]["sources"].append("duplicate.cppm")
        self.assertIn("duplicate external", self.call(success=False)["error"]["message"])

    def test_transitive_chain_reaches_plan_check_and_compdb_in_dependency_order(self) -> None:
        self.manifest["dependencies"]["demo"]["components"] = ["chain"]
        for operation in ("plan", "check"):
            report = self.call(operation)
            action = self.importer(report)
            self.assertEqual(action["metadata"]["module"]["referenceOrder"], ["demo.base", "demo.middle", "demo.core"])
            self.assertNotIn("demo.unused", action["metadata"]["module"]["references"])
            arguments = self.paths(action["arguments"])
            positions = []
            for name, filename in (("demo.base", "base.ifc"), ("demo.middle", "middle.ifc"), ("demo.core", "demo.core.ifc")):
                file = (self.root / "installed/lib/cxxmodules" / filename).as_posix()
                positions.append(arguments.index(name + "=" + file))
                self.assertIn(file, self.paths(action["inputs"]))
            self.assertEqual(positions, sorted(positions))
            self.assertEqual(arguments.count("/reference"), 3)
        database = self.call("compdb")
        self.assertEqual(database["commands"][0]["arguments"].count("/reference"), 3)

    def test_shared_transitive_provider_is_not_referenced_twice(self) -> None:
        self.manifest["dependencies"]["demo"]["components"] = ["chain"]
        file = self.root / "installed/share/DemoModules/modules-transitive.json"
        document = json.loads(file.read_text(encoding="utf-8"))
        document["modules"][0]["imports"].append("demo.base")
        file.write_text(json.dumps(document), encoding="utf-8")
        action = self.importer(self.call())
        self.assertEqual(action["metadata"]["module"]["referenceOrder"], ["demo.base", "demo.middle", "demo.core"])
        self.assertEqual(action["arguments"].count("/reference"), 3)

    def test_cycle_and_missing_import_report_the_explicit_metadata_source(self) -> None:
        self.manifest["dependencies"]["demo"]["components"] = ["chain"]
        file = self.root / "installed/share/DemoModules/modules-transitive.json"
        original = json.loads(file.read_text(encoding="utf-8"))
        cycle = json.loads(json.dumps(original))
        cycle["modules"][3]["imports"] = ["demo.core"]
        file.write_text(json.dumps(cycle), encoding="utf-8")
        message = self.call(success=False)["error"]["message"]
        self.assertIn("import cycle", message)
        self.assertIn("demo.core", message)
        self.assertIn("modules-transitive.json", message)
        missing = json.loads(json.dumps(original))
        missing["modules"][0]["imports"] = ["not.installed"]
        file.write_text(json.dumps(missing), encoding="utf-8")
        message = self.call(success=False)["error"]["message"]
        self.assertIn("explicitly selected installed provider for not.installed", message)
        self.assertIn("modules-transitive.json", message)

    def test_explicit_cps_requires_supplies_cross_package_module_provider(self) -> None:
        self.manifest["dependencies"]["demo"] = {"cps": "CrossModules",
            "descriptor": "../installed/lib/cps/CrossModules/CrossModules.cps", "components": ["core"], "configuration": "Debug"}
        action = self.importer(self.call("check"))
        self.assertEqual(action["metadata"]["module"]["referenceOrder"], ["base.core", "demo.core"])
        self.assertEqual(len(action["metadata"]["cpsModuleMetadata"]), 2)
        self.assertEqual(action["arguments"].count("/reference"), 2)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, metavar="LOCAL_EXE")
    options = parser.parse_args(argv)
    InstalledIfcCommands.cx = str(Path(options.cx).resolve())
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(InstalledIfcCommands))
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
