#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unit cases for native generated actions and their static migration entries.

Usage: python tests/generated_files.py --cx /absolute/path/to/cx
This suite compiles no C++ project and never invokes CMake or Ninja. Explicit
runner cases execute only this suite's Python fixture when the suite is run.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest


FIXTURES = Path(__file__).parent / "fixtures" / "generated_files"
CX = None


class GeneratedFiles(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_generated_unit_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name)

    def fixture(self, name):
        directory = self.root / name
        shutil.copytree(FIXTURES / name, directory)
        shutil.copyfile(FIXTURES / "generator.py", directory / "generator.py")
        (directory / "commands.json").write_text("{}\n", encoding="utf-8")
        return directory

    def call(self, directory, *arguments):
        result = subprocess.run(
            [str(CX), *map(str, arguments), "--json"], cwd=directory,
            text=True, encoding="utf-8", capture_output=True, timeout=30)
        try:
            value = json.loads(result.stdout)
        except json.JSONDecodeError as error:
            self.fail("command did not return JSON: " + result.stdout + result.stderr + str(error))
        return result, value

    def plan(self, directory, kind, profile=None):
        arguments = ["generate", kind, "--root", directory, "--from", directory / "commands.json"]
        if profile:
            arguments += ["--profile", profile]
        result, value = self.call(directory, *arguments)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(value["schema"], "cx-generated-plan/1")
        return value

    def test_cmake_action_sequence_and_phony_command(self):
        directory = self.fixture("cmake_chain")
        plan = self.plan(directory, "cmake", "Debug")
        by_output = {output: action for action in plan["actions"] for output in action["outputs"]}
        seed = by_output["cx-generated/Debug/seed.txt"]
        generated = by_output["cx-generated/Debug/generated.cpp"]
        self.assertIn(seed["id"], generated["dependsOn"])
        self.assertEqual(generated["directory"], "cx-generated/Debug")
        self.assertEqual(generated["arguments"][0], "../../generator.py")
        self.assertIn("cx-generated/Debug/generated.hpp", generated["outputs"])
        self.assertTrue(any(action.get("always") and action["outputs"] == [] for action in plan["actions"]))
        self.assertFalse((directory / "cx-generated").exists())

    def test_cmake_target_configuration_contains_producers(self):
        directory = self.fixture("cmake_chain")
        result, value = self.call(directory, "migrate", "cmake", "--config", "Debug")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        targets = value["builds"][0]["configs"][0]["targets"]
        native = next(target for target in targets if target["name"] == "app")["config"]["native"]
        actions = native["generators"]["actions"]
        self.assertIn("cx-generated/Debug/generated.cpp", native["sources"])
        self.assertTrue(any("cx-generated/Debug/generated.cpp" in action["outputs"] for action in actions))
        self.assertEqual(len({action["id"] for action in actions}), len(actions))

    def test_configuration_outputs_have_separate_directories(self):
        directory = self.fixture("cmake_chain")
        debug = self.plan(directory, "cmake", "Debug")
        release = self.plan(directory, "cmake", "Release")
        debug_outputs = {item["path"] for item in debug["outputs"]}
        release_outputs = {item["path"] for item in release["outputs"]}
        self.assertTrue(debug_outputs)
        self.assertTrue(release_outputs)
        self.assertFalse(debug_outputs & release_outputs)

    def test_export_does_not_copy_future_sources_as_existing_material(self):
        directory = self.fixture("cmake_chain")
        destination = self.root / "candidate"
        result, value = self.call(directory, "migrate", "cmake", "--config", "Debug", "--out", destination)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        members = tomllib.loads((destination / "cx.toml").read_text(encoding="utf-8"))["workspace"]["members"]
        manifest = destination / next(iter(members.values())) / "cx.toml"
        native = tomllib.loads(manifest.read_text(encoding="utf-8"))["native"]
        self.assertIn("generators", native)
        self.assertFalse((destination / "cx-generated/Debug/generated.cpp").exists())
        self.assertEqual((destination / "cx-generated/Debug/seed-base.txt").read_text().strip(), "42")
        self.assertTrue((destination / "generator.py").is_file())

    def test_ninja_generated_source_depfile_and_response_arguments(self):
        directory = self.fixture("ninja_chain")
        plan = self.plan(directory, "ninja")
        by_output = {output: action for action in plan["actions"] for output in action["outputs"]}
        seed = by_output["seed.txt"]
        generated = by_output["generated.cpp"]
        self.assertIn(seed["id"], generated["dependsOn"])
        self.assertEqual(generated["depfile"], "generated.d")
        self.assertIn("--mode", generated["arguments"])
        self.assertNotIn("@generated.rsp", generated["arguments"])
        self.assertIn("ready", generated["provenance"]["orderOnlyInputs"])
        self.assertEqual(generated["origin"]["file"], "build.ninja")
        self.assertFalse((directory / "generated.cpp").exists())

    def test_ninja_target_contains_generated_translation_unit(self):
        directory = self.fixture("ninja_chain")
        result, value = self.call(directory, "migrate", "ninja")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        target = next(target for target in value["builds"][0]["configs"][0]["targets"] if target["name"] == "app")
        native = target["config"]["native"]
        self.assertIn("generated.cpp", native["sources"])
        self.assertTrue(native["generators"]["actions"])

    def test_shell_rejection_points_at_upstream_command(self):
        for fixture, kind, profile, filename in (
            ("cmake_shell", "cmake", "Debug", "CMakeLists.txt"),
            ("ninja_shell", "ninja", None, "build.ninja"),
        ):
            with self.subTest(kind=kind):
                directory = self.fixture(fixture)
                args = ["generate", kind, "--root", directory, "--from", directory / "commands.json"]
                if profile:
                    args += ["--profile", profile]
                result, value = self.call(directory, *args)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(filename + ":", value["error"]["message"])
                self.assertIn("shell", value["error"]["message"].lower())

    def write_request(self, value):
        request = self.root / "request.json"
        request.write_text(json.dumps(value), encoding="utf-8")
        return request

    def test_tools_permission_is_required_before_execution_or_directory_creation(self):
        request = self.write_request({"actions": [{
            "id": "denied", "program": "missing-unapproved-tool", "arguments": [],
            "directory": "new-directory", "inputs": [], "outputs": ["new-directory/output.txt"],
            "dependsOn": [], "environment": {},
        }]})
        result, value = self.call(self.root, "project", "generate", "run", "--root", self.root, "--from", request)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(value["error"]["code"], "tools-not-allowed")
        self.assertFalse((self.root / "new-directory").exists())

    def test_generator_failure_retains_partial_output_and_skips_dependents(self):
        shutil.copyfile(FIXTURES / "generator.py", self.root / "generator.py")
        actions = [
            {"id": "seed", "program": sys.executable,
             "arguments": ["generator.py", "--mode", "seed", "--output", "seed.txt"],
             "directory": ".", "inputs": ["generator.py"], "outputs": ["seed.txt"],
             "dependsOn": [], "environment": {}},
            {"id": "failed", "program": sys.executable,
             "arguments": ["-c", "import sys; sys.exit(7)"],
             "directory": ".", "inputs": ["seed.txt"], "outputs": ["failed.txt"],
             "dependsOn": ["seed"], "environment": {}},
            {"id": "later", "program": sys.executable,
             "arguments": ["generator.py", "--mode", "seed", "--output", "later.txt"],
             "directory": ".", "inputs": [], "outputs": ["later.txt"],
             "dependsOn": ["failed"], "environment": {}},
        ]
        request = self.write_request({"actions": actions})
        result, value = self.call(self.root, "project", "generate", "run", "--allow-tools", "--root", self.root, "--from", request)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(value["ok"])
        self.assertEqual((self.root / "seed.txt").read_text().strip(), "42")
        states = {entry["id"]: entry for entry in value["results"]}
        self.assertEqual(states["failed"]["status"], 7)
        self.assertEqual(states["later"]["state"], "skipped")
        self.assertFalse((self.root / "later.txt").exists())

    def test_action_dependency_cycle_is_rejected(self):
        actions = []
        for name, dependency in (("a", "b"), ("b", "a")):
            actions.append({"id": name, "program": "unused", "arguments": [], "directory": ".",
                            "inputs": [], "outputs": [name + ".txt"], "dependsOn": [dependency], "environment": {}})
        request = self.write_request({"actions": actions})
        result, value = self.call(self.root, "project", "generate", "plan", "--root", self.root, "--from", request)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(value["error"]["code"], "generator-plan-cycle")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    known, remaining = parser.parse_known_args()
    CX = known.cx.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
