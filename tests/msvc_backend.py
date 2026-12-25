#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""MSVC plan/graph unit cases with a fixed, explicit toolchain descriptor.

Usage: python tests/msvc_backend.py --cx /absolute/path/to/cx
The cases invoke only cx msvc plan, compdb and run-plan. No case invokes
discover, build, check, run, cl.exe, link.exe, lib.exe, rc.exe or mt.exe.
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


FIXTURES = Path(__file__).parent / "fixtures" / "msvc"
CX = None


def path_text(value):
    return value.as_posix()


class MsvcBackend(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cx_msvc_unit_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name) / "project"
        shutil.copytree(FIXTURES, self.root)
        self.request = json.loads((self.root / "project.json").read_text(encoding="utf-8"))

    def package(self, name, request=None):
        request = self.request if request is None else request
        return next(item for item in request["graph"]["packages"] if item["id"] == name)

    def call(self, operation="plan", request=None, extra=(), arguments=()):
        declaration = self.request if request is None else request
        source = self.root / "request.json"
        source.write_text(json.dumps(declaration), encoding="utf-8")
        command = [str(CX), "backend", "msvc", operation, "--root", str(self.root), "--from", str(source), "--json", *map(str, extra)]
        if arguments:
            command += ["--", *arguments]
        result = subprocess.run(command, cwd=self.root, text=True, encoding="utf-8", capture_output=True, timeout=30)
        try:
            value = json.loads(result.stdout)
        except json.JSONDecodeError:
            self.fail("MSVC command did not return one JSON document: " + result.stdout + result.stderr)
        return result, value

    def plan(self, request=None):
        result, value = self.call(request=request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(value["format"], "cx-msvc-plan/1")
        return value

    def error(self, request, code, fragment, operation="plan"):
        result, value = self.call(operation, request)
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertEqual(value["error"]["code"], code)
        self.assertIn(fragment.lower(), value["error"]["message"].lower())

    def action(self, plan, package, kind):
        return next(item for item in plan["actions"] if item["kind"] == kind and item.get("metadata", {}).get("package") == package)

    def filename(self, value):
        return value.replace("\\", "/").rsplit("/", 1)[-1]

    def test_dependency_first_packages_and_target_survive_plan(self):
        plan = self.plan()
        self.assertEqual(plan["graph"]["packages"], ["base", "bridge", "app"])
        self.assertEqual([(item["metadata"]["package"], item["kind"]) for item in plan["actions"]],
                         [("base", "compile"), ("base", "archive"), ("bridge", "compile"),
                          ("bridge", "resource"), ("bridge", "link"), ("app", "compile"), ("app", "link")])
        self.assertEqual(self.filename(plan["target"]["output"]), "runner.exe")
        self.assertEqual(plan["target"]["kind"], "app")
        self.assertEqual(plan["execution"], "not-started")
        self.assertFalse((self.root / "out").exists())
        self.assertFalse((self.root / ".cx").exists())

    def test_source_compile_flags_and_dependency_outputs_reach_action(self):
        action = self.action(self.plan(), "app", "compile")
        args = action["arguments"]
        self.assertEqual(args[-1], path_text(self.root / "src/app.cpp"))
        for option in ["/c", "/TP", "/std:c++20", "/MDd", "/EHsc", "/Zi", "/DAPP_FEATURE=1"]:
            self.assertIn(option, args)
        self.assertIn("/I" + path_text(self.root / "include"), args)
        self.assertIn("/FI" + path_text(self.root / "include/config.hpp"), args)
        self.assertIn("/sourceDependencies", args)
        self.assertEqual(action["metadata"]["dependencyFile"], path_text(self.root / "out/app/app.deps.json"))
        self.assertEqual({self.filename(item) for item in action["outputs"]}, {"app.obj", "compile.pdb", "app.deps.json"})
        self.assertEqual(action["environment"]["CL"], "")
        self.assertEqual(action["environment"]["_CL_"], "")

    def test_static_interface_libraries_reach_dll_and_import_lib_reaches_app(self):
        plan = self.plan()
        archive = self.action(plan, "base", "archive")
        bridge = self.action(plan, "bridge", "link")
        app = self.action(plan, "app", "link")
        self.assertNotIn("kernel32.lib", archive["arguments"])
        self.assertIn("kernel32.lib", bridge["arguments"])
        self.assertIn(path_text(self.root / "out/base/base.lib"), bridge["arguments"])
        self.assertIn("/LIBPATH:" + path_text(self.root / "vendor/lib"), bridge["arguments"])
        self.assertIn("/DLL", bridge["arguments"])
        self.assertIn("/IMPLIB:" + path_text(self.root / "out/bridge/bridge.lib"), bridge["arguments"])
        self.assertIn(path_text(self.root / "out/bridge/bridge.lib"), app["inputs"])
        self.assertNotIn(path_text(self.root / "out/bridge/bridge.dll"), app["inputs"])
        self.assertIn(path_text(self.root / "out/bridge/bridge.lib"), bridge["outputs"])
        self.assertTrue(bridge["metadata"]["importLibraryRequiresExports"])

    def test_resource_material_and_manifest_merge_are_explicit(self):
        plan = self.plan()
        resource = self.action(plan, "bridge", "resource")
        self.assertEqual(resource["directory"], path_text(self.root / "assets"))
        self.assertIn(path_text(self.root / "assets/message.txt"), resource["inputs"])
        self.assertIn(path_text(self.root / "assets/resource.h"), resource["inputs"])
        self.assertIn("/c65001", resource["arguments"])
        self.assertIn("/DRESOURCE_BUILD=1", resource["arguments"])
        bridge = self.action(plan, "bridge", "link")
        self.assertIn(path_text(self.root / "out/bridge/bridge.res"), bridge["inputs"])
        self.assertIn("/MANIFEST:EMBED,ID=2", bridge["arguments"])
        self.assertIn("/MANIFESTINPUT:" + path_text(self.root / "assets/dll.manifest"), bridge["arguments"])
        self.assertIn("/MANIFEST:EMBED,ID=1", self.action(plan, "app", "link")["arguments"])
        self.assertFalse(any(item["kind"] == "manifest" for item in plan["actions"]))

    def test_syntax_only_plan_contains_no_object_resource_or_link_outputs(self):
        self.request["mode"] = "syntax-only"
        plan = self.plan()
        self.assertEqual(plan["mode"], "syntax-only")
        self.assertEqual(len(plan["actions"]), 3)
        for action in plan["actions"]:
            self.assertEqual(action["kind"], "syntax-check")
            self.assertEqual(action["outputs"], [])
            self.assertIn("/Zs", action["arguments"])
            self.assertNotIn("/sourceDependencies", action["arguments"])
            self.assertFalse(any(item.startswith(("/Fo", "/Fd")) for item in action["arguments"]))

    def test_compilation_database_includes_program_and_each_source(self):
        result, database = self.call("compdb")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(database["format"], "cx-msvc-compilation-database/1")
        self.assertEqual({self.filename(item["file"]) for item in database["commands"]}, {"base.cpp", "bridge.cpp", "app.cpp"})
        for command in database["commands"]:
            self.assertEqual(command["arguments"][0], "cl.exe")
            self.assertIn(command["file"], command["arguments"])
            self.assertEqual(Path(command["directory"]), self.root)
            self.assertTrue(command["output"].endswith(".obj"))

    def test_compilation_database_out_is_standard_json_array(self):
        target = self.root / "compile_commands.json"
        result, database = self.call("compdb", extra=("--out", target))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(target.read_text(encoding="utf-8")), database["commands"])

    def test_syntax_compilation_database_has_no_false_output(self):
        self.request["mode"] = "syntax-only"
        result, database = self.call("compdb")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for command in database["commands"]:
            self.assertIn("/Zs", command["arguments"])
            self.assertNotIn("output", command)

    def test_run_plan_uses_retained_app_and_its_dll_runtime_directory(self):
        result, action = self.call("run-plan")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(action["kind"], "program")
        self.assertEqual(action["program"], path_text(self.root / "out/app/runner.exe"))
        self.assertEqual(action["arguments"], ["two words", 'embedded"quote', "trailing\\"])
        self.assertEqual(action["environment"]["PATH"], path_text(self.root / "out/bridge") + ";C:/declared-msvc/bin")
        self.assertEqual(action["outputs"], [])

    def test_run_plan_arguments_override_target_arguments(self):
        result, action = self.call("run-plan", arguments=("argument with spaces", 'a"b', "tail\\"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(action["arguments"], ["argument with spaces", 'a"b', "tail\\"])

    def test_workspace_entries_do_not_replace_selected_app_or_its_identity(self):
        self.request["graph"]["entries"] = ["app", "utility"]
        plan = self.plan()
        self.assertIn("utility", plan["graph"]["packages"])
        self.assertEqual(self.filename(plan["target"]["output"]), "runner.exe")
        self.assertEqual(plan["identity"]["runtime"], "MDd")
        self.assertEqual(plan["target"]["runtimeDirectories"], [path_text(self.root / "out/bridge")])

    def test_order_only_dependency_builds_without_linking_its_foreign_crt(self):
        package = self.package("app")
        package["dependencies"].append("utility")
        package["linkDependencies"] = ["bridge"]
        plan = self.plan()
        self.assertLess(plan["graph"]["packages"].index("utility"), plan["graph"]["packages"].index("app"))
        app = self.action(plan, "app", "link")
        self.assertNotIn(path_text(self.root / "out/utility/utility.exe"), app["inputs"])

    def test_unselected_package_does_not_expand_unsupported_translation_unit(self):
        self.package("utility")["units"][0]["source"] = "unused.cpp2"
        self.assertNotIn("utility", self.plan()["graph"]["packages"])

    def test_each_architecture_reaches_link_machine(self):
        for target, switch in [("x64", "X64"), ("x86", "X86"), ("arm64", "ARM64")]:
            with self.subTest(target=target):
                request = copy.deepcopy(self.request)
                request["descriptor"]["target"] = target
                plan = self.plan(request)
                self.assertIn("/MACHINE:" + switch, self.action(plan, "app", "link")["arguments"])

    def test_strict_cpp2_and_cpp29_are_explicitly_refused(self):
        for field, code, fragment in [("strict", "msvc_strict", "Strict"), ("cpp2", "msvc_cpp2", "Cpp2")]:
            with self.subTest(field=field):
                request = copy.deepcopy(self.request)
                request[field] = True
                self.error(request, code, fragment)
        request = copy.deepcopy(self.request)
        self.package("base", request)["units"][0]["standard"] = 29
        self.error(request, "msvc_language", "C++29")
        request = copy.deepcopy(self.request)
        self.package("base", request)["units"][0]["source"] = "src/base.cpp2"
        self.error(request, "msvc_cpp2", "Cpp2")

    def test_cpp23_preview_requires_declared_capability(self):
        self.package("base")["units"][0]["standard"] = 23
        self.error(self.request, "invalid_compile_request", "preview is unavailable")
        self.request["descriptor"]["capabilities"]["cxx23Preview"] = True
        self.assertIn("/std:c++23preview", self.action(self.plan(), "base", "compile")["arguments"])

    def test_dependency_capability_is_not_fabricated(self):
        self.request["descriptor"]["capabilities"]["sourceDependencies"] = False
        self.error(self.request, "invalid_compile_request", "sourceDependencies capability")

    def test_linked_abi_and_unit_runtime_mismatches_are_refused(self):
        for field, value in [("runtime", "MTd"), ("configuration", "release"), ("target", "arm64"),
                             ("toolsetVersion", "14.38.0"), ("sdkVersion", "10.0.19041.0"), ("family", "gcc")]:
            with self.subTest(field=field):
                request = copy.deepcopy(self.request)
                self.package("base", request)["abi"][field] = value
                self.error(request, "native-graph-invalid", field)
        request = copy.deepcopy(self.request)
        self.package("base", request)["units"][0]["runtime"] = "MTd"
        self.error(request, "native-graph-invalid", "runtime")

    def test_cycle_missing_dependency_and_omitted_entry_are_refused(self):
        request = copy.deepcopy(self.request)
        self.package("base", request)["dependencies"] = ["app"]
        self.error(request, "native-graph-invalid", "cycle")
        request = copy.deepcopy(self.request)
        self.package("base", request)["dependencies"] = ["absent"]
        self.error(request, "native-graph-invalid", "missing")
        request = copy.deepcopy(self.request)
        request["graph"]["entries"] = ["utility"]
        self.error(request, "native-graph-invalid", "selected entry")

    def test_external_object_requires_full_compatible_msvc_identity(self):
        abi = {"family": "msvc", "target": "x64", "toolsetVersion": "14.40.33807",
               "sdkVersion": "10.0.22621.0", "runtime": "MDd", "configuration": "dev"}
        package = self.package("base")
        package["externalObjects"] = [{"path": "vendor/runtime.obj", "abi": abi}]
        self.assertIn(path_text(self.root / "vendor/runtime.obj"), self.action(self.plan(), "base", "archive")["inputs"])
        del abi["sdkVersion"]
        self.error(self.request, "native-graph-invalid", "incomplete")

    def test_resource_and_foreign_archive_errors_remain_explicit(self):
        request = copy.deepcopy(self.request)
        self.package("base", request)["target"]["manifest"] = {"source": "assets/app.manifest"}
        self.error(request, "msvc_link_invalid", "static archive")
        request = copy.deepcopy(self.request)
        self.package("app", request)["target"]["libraries"] = ["libforeign.a"]
        self.error(request, "msvc_link_invalid", ".lib")
        request = copy.deepcopy(self.request)
        self.package("bridge", request)["target"]["resources"][0]["output"] = "wrong.obj"
        self.error(request, "msvc_link_invalid", ".res")

    def test_output_collision_and_undeclared_target_object_are_refused(self):
        request = copy.deepcopy(self.request)
        self.package("app", request)["units"][0]["object"] = "out/base/base.obj"
        self.error(request, "native-graph-invalid", "output collision")
        request = copy.deepcopy(self.request)
        self.package("base", request)["target"]["objects"] = ["vendor/undeclared.obj"]
        self.error(request, "native-graph-invalid", "declared MSVC units")

    def test_free_compiler_options_cannot_override_declared_runtime_or_source(self):
        for option in ["/MD", "/Tcother.c", "/Foelsewhere.obj", "@extra.rsp"]:
            with self.subTest(option=option):
                request = copy.deepcopy(self.request)
                self.package("base", request)["units"][0]["options"] = [option]
                self.error(request, "invalid_compile_request", "free MSVC compiler option")

    def test_run_refuses_library_and_undocumented_cross_architecture(self):
        request = copy.deepcopy(self.request)
        request["graph"]["entry"] = "base"
        self.error(request, "msvc-run", "only app", "run-plan")
        request = copy.deepcopy(self.request)
        request["descriptor"]["target"] = "arm64"
        self.error(request, "msvc-run", "emulation", "run-plan")
        request["descriptor"]["hostEmulation"] = ["arm64"]
        result, action = self.call("run-plan", request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(action["kind"], "program")

    def test_standalone_target_and_link_arguments_use_request_root(self):
        package = copy.deepcopy(self.package("app"))
        package["target"]["objects"] = [package["units"][0]["object"]]
        package["target"]["abi"] = {"family": "msvc", "target": "x64", "toolsetVersion": "14.40.33807",
                                    "sdkVersion": "10.0.22621.0", "runtime": "MDd", "configuration": "dev"}
        package["units"][0].update(runtime="MDd", configuration="dev")
        request = {"descriptor": self.request["descriptor"], "units": package["units"], "target": package["target"]}
        plan = self.plan(request)
        self.assertEqual(plan["target"]["output"], path_text(self.root / "out/app/runner.exe"))
        self.assertIn("/OUT:" + path_text(self.root / "out/app/runner.exe"), plan["actions"][-1]["arguments"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.absolute()
    unittest.main(argv=[sys.argv[0], *remaining])
