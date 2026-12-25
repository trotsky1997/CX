#!/usr/bin/env python3
"""Local-material Ninja dyndep migration cases. No Ninja recipe is executed.

This file is test source only for the current development stage. Its future CLI
cases invoke CX migration/planning and never launch Ninja, compilers or fixtures.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

CX = None
FIXTURES = Path(__file__).parent / "fixtures/ninja_dyndep"


class NinjaDyndepMaterial(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_ninja_dyndep_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name)
        shutil.copytree(FIXTURES / "generated", self.root, dirs_exist_ok=True)

    def call(self, *arguments, cwd=None):
        completed = subprocess.run([str(CX), *map(str, arguments), "--json"], cwd=cwd or self.root,
            capture_output=True, text=True, encoding="utf-8", timeout=30)
        return completed, json.loads(completed.stdout)

    def migrate(self, *arguments):
        return self.call("migrate", "ninja", *arguments)

    def graph(self, report):
        return report["builds"][0]["configs"][0]

    def app(self, report):
        return next(target for target in self.graph(report)["targets"] if target["name"] == "app")

    def test_real_entry_binds_header_outputs_inputs_and_restat(self):
        completed, report = self.migrate()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        app = self.app(report)
        native = app["config"]["native"]
        self.assertEqual(native["sources"], ["generated.cpp"])
        action = native["generators"]["actions"][0]
        self.assertTrue(action["restat"])
        self.assertIn("generated.hpp", action["outputs"])
        self.assertIn("extra.txt", action["inputs"])
        self.assertIn("generated.dd", action["orderOnly"])
        self.assertEqual(action["provenance"]["dyndep"]["recordOrigin"]["line"], 2)
        self.assertFalse(action["provenance"]["dyndep"]["producerExecuted"])
        self.assertIn("config.hpp", app["auxiliary"])
        self.assertFalse((self.root / "generated.cpp").exists())
        self.assertFalse((self.root / "generated.hpp").exists())

    def test_generate_entry_preserves_native_action_semantics(self):
        commands = self.root / "commands.json"
        commands.write_text("{}\n", encoding="utf-8")
        completed, report = self.call("project", "generate", "ninja", "--root", self.root, "--from", commands)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        action = report["actions"][0]
        self.assertTrue(action["restat"])
        self.assertIn("generated.hpp", action["outputs"])
        self.assertIn("extra.txt", action["inputs"])

    def test_missing_material_does_not_run_its_declared_producer(self):
        (self.root / "generated.dd").unlink()
        with (self.root / "build.ninja").open("a", encoding="utf-8") as output:
            output.write("\nrule scan\n  command = python3 scanner.py\nbuild generated.dd: scan scanner.py\n")
        (self.root / "scanner.py").write_text("raise RuntimeError('must never run')\n", encoding="utf-8")
        completed, report = self.migrate()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "migration-dyndep-missing")
        self.assertIn("build.ninja:10:3:", report["error"]["message"])
        self.assertFalse((self.root / "generated.dd").exists())

    def test_unused_missing_dyndep_is_outside_selected_closure(self):
        with (self.root / "build.ninja").open("a", encoding="utf-8") as output:
            output.write("\nbuild unrelated.o: compile unavailable.cpp || unavailable.dd\n  dyndep = unavailable.dd\n")
        completed, report = self.migrate()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertEqual(self.app(report)["config"]["native"]["sources"], ["generated.cpp"])

    def test_unrepresented_bmi_output_has_the_dd_source_location(self):
        (self.root / "generated.dd").write_text(
            "ninja_dyndep_version = 1\n"
            "build generated.cpp | generated.hpp: dyndep | extra.txt\n"
            "  restat = 1\n"
            "build generated.o | generated.pcm: dyndep | generated.hpp\n", encoding="utf-8")
        completed, report = self.migrate()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "migration-dyndep-output")
        self.assertIn("generated.dd:4:", report["error"]["message"])

    def test_bmi_input_and_validations_are_explicit_boundaries(self):
        original = (self.root / "generated.dd").read_text(encoding="utf-8")
        (self.root / "generated.dd").write_text(original.replace("generated.hpp config.hpp", "provider.pcm"), encoding="utf-8")
        completed, report = self.migrate()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "migration-dyndep-module")
        self.assertIn("generated.dd:4:", report["error"]["message"])
        (self.root / "generated.dd").write_text(original, encoding="utf-8")
        ninja = (self.root / "build.ninja").read_text(encoding="utf-8")
        (self.root / "build.ninja").write_text(ninja.replace(
            "build generated.o: compile generated.cpp || generated.dd",
            "build generated.o: compile generated.cpp || generated.dd |@ validation-output"), encoding="utf-8")
        completed, report = self.migrate()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "migration-dyndep-validation")

    def test_dyndep_must_be_a_declared_input(self):
        ninja = (self.root / "build.ninja").read_text(encoding="utf-8")
        (self.root / "build.ninja").write_text(ninja.replace(" || generated.dd", ""), encoding="utf-8")
        completed, report = self.migrate()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "migration-dyndep-input")

    def test_implicit_compiled_dependency_is_build_order_not_link_operand(self):
        root = self.root / "order"
        shutil.copytree(FIXTURES / "compile_order", root)
        completed, report = self.call("migrate", "ninja", cwd=root)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        app = self.app(report)
        self.assertEqual(app["orderOnly"], ["first.o"])
        self.assertEqual(app["dependencies"], [])
        self.assertEqual(app["config"]["native"]["sources"], ["second.cpp"])

    def test_existing_scanner_material_keeps_regeneration_unrepresented(self):
        with (self.root / "build.ninja").open("a", encoding="utf-8") as output:
            output.write("\nrule scan\n  command = python3 scanner.py\nbuild generated.dd: scan scanner.py\n")
        (self.root / "scanner.py").write_text("raise RuntimeError('not a migration action')\n", encoding="utf-8")
        completed, report = self.migrate()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        constraints = self.graph(report)["generatorConstraints"]
        self.assertEqual(len(constraints), 1)
        self.assertFalse(constraints[0]["represented"])
        self.assertFalse(constraints[0]["executed"])
        actions = self.app(report)["config"]["native"]["generators"]["actions"]
        self.assertFalse(any("generated.dd" in action["outputs"] for action in actions))

    def test_separate_build_tree_captures_dd_as_configuration_material(self):
        source, build = self.root / "source", self.root / "outside-build"
        source.mkdir()
        build.mkdir()
        (source / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
        (source / "config.hpp").write_text("#pragma once\n", encoding="utf-8")
        (build / "build.ninja").write_text(
            "rule cc\n  command = c++ -std=c++20 -c $in -o $out\n"
            "rule link\n  command = c++ $in -o $out\n"
            "build main.o: cc ../source/main.cpp || main.dd\n  dyndep = main.dd\n"
            "build app: link main.o\ndefault app\n", encoding="utf-8")
        (build / "main.dd").write_text("ninja_dyndep_version = 1\nbuild main.o: dyndep | ../source/config.hpp\n", encoding="utf-8")
        completed, report = self.call("migrate", "ninja", "--from-build", build, cwd=source)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        app = self.app(report)
        self.assertEqual(app["config"]["native"]["sources"], ["main.cpp"])
        self.assertIn("cx-generated/ninja/Ninja/dyndep/main.dd", app["auxiliary"])
        self.assertFalse((source / "cx-generated").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    arguments, rest = parser.parse_known_args()
    CX = Path(arguments.cx).resolve()
    unittest.main(argv=[sys.argv[0], *rest])
