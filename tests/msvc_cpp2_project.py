#!/usr/bin/env python3
"""MSVC Cpp2 pending-stage and product-entry cases; source only in this batch.

Every CLI case uses planning, explicit --dry-run, or an early error. Neither CXC,
cl.exe nor a generated application is launched by these cases. The ordinary
build/check/run cases use directory-only toolchain fixtures for discovery.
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


class MsvcCpp2Project(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_msvc_cpp2_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name)
        shutil.copytree(FIXTURES / "msvc_cpp2", self.root, dirs_exist_ok=True)
        self.descriptor = json.loads((FIXTURES / "msvc/project.json").read_text(encoding="utf-8"))["descriptor"]
        self.manifest = {"name": "msvc-cpp2-app", "cpp": 20, "safety": {"mode": "strict"},
            "toolchain": {"compiler": "msvc"}, "cppfront": {"mode": "mixed"},
            "native": {"kind": "app", "sources": ["src/main.cpp2"]}}

    def call(self, operation="plan", extra=()):
        source = self.root / "request.json"
        source.write_text(json.dumps({"descriptor": self.descriptor, "manifest": self.manifest}), encoding="utf-8")
        completed = subprocess.run([str(CX), "backend", "msvc", operation, "--root", str(self.root), "--from", str(source), "--json", *extra],
                                   cwd=self.root, capture_output=True, encoding="utf-8", text=True, timeout=30)
        return completed, json.loads(completed.stdout)

    def pending(self, plan):
        self.assertEqual(plan["execution"], "not-started")
        self.assertTrue(plan["deferredCpp2"])
        self.assertEqual(plan["planning"], "awaiting-cpp2-strict-preconditions")
        self.assertEqual(plan["actions"], [])
        stage = plan["cpp2Stages"][0]
        self.assertTrue(stage["strict"]["required"])
        self.assertFalse(stage["strict"]["msvcTargetProof"])
        self.assertEqual(stage["strict"]["execution"], "not-started")
        self.assertEqual(stage["generatedOutputs"], "pending-translation")
        self.assertTrue(stage["source"].replace("\\", "/").endswith("/src/main.cpp2"))

    def test_plan_declares_pending_frontend_and_mandatory_strict(self):
        completed, plan = self.call()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.pending(plan)
        self.assertEqual([phase["kind"] for phase in plan["phases"]],
            ["builtin-cpp2-translation", "cxc-strict-precondition", "compiler-actions"])
        self.assertFalse((self.root / ".cx").exists())

    def test_check_and_run_dry_plans_do_not_claim_success(self):
        for operation in ("check", "run"):
            with self.subTest(operation=operation):
                completed, plan = self.call(operation, ("--dry-run",))
                self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
                self.pending(plan)
                self.assertEqual(plan["mode"], "syntax-only" if operation == "check" else "build")

    def test_compdb_requires_real_translation_instead_of_empty_commands(self):
        completed, report = self.call("compdb")
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_compdb_deferred")

    def test_safety_modes_cannot_disable_or_upgrade_the_real_precondition(self):
        for mode in ("legacy", "verified"):
            with self.subTest(mode=mode):
                self.manifest["safety"]["mode"] = mode
                completed, report = self.call()
                self.assertNotEqual(completed.returncode, 0)
                self.assertEqual(report["error"]["code"], "msvc_cpp2_safety")

    def test_unconnected_features_and_unmapped_switches_are_explicit(self):
        original = copy.deepcopy(self.manifest)
        for change in ({"modules": True}, {"precompile": {"headers": ["prefix.hpp"]}},
                       {"sources": ["src/main.cpp2", "src/legacy.cpp"]}):
            with self.subTest(change=change):
                self.manifest = copy.deepcopy(original)
                self.manifest["native"].update(change)
                completed, report = self.call()
                self.assertNotEqual(completed.returncode, 0)
                self.assertEqual(report["error"]["code"], "msvc_cpp2_combination")
        self.manifest = original
        self.manifest["native"]["msvc"] = {"compileOptions": ["/clr"]}
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_cpp2_arguments")

    def test_generators_precede_the_cpp2_frontend_without_implicit_permission(self):
        self.manifest["native"]["generators"] = {"actions": [{"id": "source", "program": "not-launched.exe",
            "directory": ".", "arguments": [], "inputs": [], "outputs": ["src/main.cpp2"]}]}
        completed, plan = self.call()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.pending(plan)
        self.assertEqual(plan["phases"][0]["kind"], "generators")
        self.assertTrue(plan["phases"][0]["requiresAllowTools"])
        self.assertEqual(plan["phases"][1]["kind"], "builtin-cpp2-translation")

    def test_preview_and_target_profiles_have_explicit_boundaries(self):
        self.manifest["cpp"] = 23
        self.descriptor["capabilities"]["cxx23Preview"] = False
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_cpp2_language")
        self.descriptor["capabilities"]["cxx23Preview"] = True
        completed, plan = self.call()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.pending(plan)
        self.descriptor["target"] = "arm64"
        completed, report = self.call()
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(report["error"]["code"], "msvc_cpp2_target")

    def install_discovery_fixture(self):
        toolset_root, sdk_root = self.root / "selected-vc", self.root / "selected-sdk"
        toolset, sdk_version = "14.40.33807", "10.0.22621.0"
        selected = toolset_root / toolset
        binary = selected / "bin/Hostx64/x64"
        binary.mkdir(parents=True)
        for name in ("cl.exe", "link.exe", "lib.exe"):
            (binary / name).write_bytes(b"not a program: planning-only fixture\n")
        (selected / "include").mkdir()
        (selected / "lib/x64").mkdir(parents=True)
        for component in ("ucrt", "shared", "um", "winrt"):
            (sdk_root / "Include" / sdk_version / component).mkdir(parents=True)
        for component in ("ucrt", "um"):
            (sdk_root / "Lib" / sdk_version / component / "x64").mkdir(parents=True)
        (sdk_root / "bin" / sdk_version / "x64").mkdir(parents=True)
        with (self.root / "cx.toml").open("a", encoding="utf-8") as output:
            output.write("\n[toolchain.msvc]\n")
            output.write("toolset-root = " + json.dumps(toolset_root.as_posix()) + "\n")
            output.write("sdk-root = " + json.dumps(sdk_root.as_posix()) + "\n")
            output.write("toolset-version = " + json.dumps(toolset) + "\n")
            output.write("sdk-version = " + json.dumps(sdk_version) + "\n")

    def test_normal_cx_build_check_run_enter_the_same_stage_graph(self):
        self.install_discovery_fixture()
        for operation in ("build", "check", "run"):
            with self.subTest(operation=operation):
                completed = subprocess.run([str(CX), operation, "--dry-run", "--json"], cwd=self.root,
                    capture_output=True, encoding="utf-8", text=True, timeout=30)
                self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
                self.pending(json.loads(completed.stdout))
        self.assertFalse(list(self.root.rglob("*.obj")))
        self.assertFalse(list(self.root.rglob("*.cpp.cxmap")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    arguments, rest = parser.parse_known_args()
    CX = Path(arguments.cx).resolve()
    unittest.main(argv=[sys.argv[0], *rest])
