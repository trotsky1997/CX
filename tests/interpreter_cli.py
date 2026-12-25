"""Explicit local CX interpreter command cases. Test source only.

A future invocation supplies the real local CX executable and CXC prefix; no shell,
compiler discovery probe, background hook or test runner is called on import.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import Sequence

FIXTURES = Path(__file__).parent / "fixtures" / "interpreter-project"
C_FIXTURES = Path(__file__).parent / "fixtures" / "interpreter-c-project"
LIFETIME_FIXTURES = Path(__file__).parent / "fixtures" / "interpreter-lifetime-project"


class InterpreterCommands(unittest.TestCase):
    cx: str
    cxc: str
    repl: str
    cxc_source_root: Path | None = None

    def invoke(self, args: Sequence[str], cwd: Path, source: str | None = None) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [self.cx, *args], cwd=cwd, input=source, text=True, encoding="utf-8",
            capture_output=True, check=False, timeout=15, shell=False,
            env={**os.environ, "CX_CXC": self.cxc, "CX_CXC_REPL": self.repl, "NO_COLOR": "1"},
        )

    def result(self, execution: subprocess.CompletedProcess[str], value: int | float) -> dict:
        self.assertEqual(execution.returncode, 0, execution.stderr or execution.stdout)
        record = json.loads(execution.stdout)
        self.assertIs(record["ok"], True)
        self.assertEqual(record["mode"], "interpret")
        self.assertEqual(record["value"], value)
        return record

    def rejected(self, execution: subprocess.CompletedProcess[str], text: str) -> None:
        self.assertNotEqual(execution.returncode, 0, execution.stdout)
        self.assertIn(text.lower(), (execution.stdout + execution.stderr).lower())

    def project(self, directory: str) -> Path:
        destination = Path(directory) / "project"
        shutil.copytree(FIXTURES, destination)
        return destination

    def test_eval_and_repl_use_real_interpreter_without_compilation(self) -> None:
        self.result(self.invoke(["tool", "eval", "--mode", "interpret", "--json", "6 * 7"], FIXTURES), 42)
        session = self.invoke(["repl", "--mode", "interpret", "--json"],
                              FIXTURES, "int kept = 41;\nkept + 1\n:quit\n")
        self.assertEqual(session.returncode, 0, session.stderr)
        records = [json.loads(line) for line in session.stdout.splitlines()]
        self.assertEqual(records[1]["value"], 42)
        self.assertEqual(records[2]["kind"], "quit")

    def test_run_source_and_project_default_share_native_interpreter(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-") as directory:
            project = self.project(directory)
            self.result(self.invoke(["run", "--json"], project), 42)
            self.result(self.invoke(["run", "--mode", "interpret", "--json", "main.cpp"], project), 42)
            self.assertFalse((project / ".cx").exists(), "interpret route should not create a build cache")
            self.assertFalse((project / "a.out").exists())
            self.assertFalse((project / "a.exe").exists())

    def test_entry_and_zero_budget_overrides_are_consumed(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-entry-") as directory:
            project = self.project(directory)
            self.result(self.invoke(["run", "--mode", "interpret", "--entry", "calculate",
                                     "--json", "entry.cpp"], project), 42)
            exhausted = self.invoke(["run", "--json", "--max-steps", "0"], project)
            self.assertNotEqual(exhausted.returncode, 0)
            record = json.loads(exhausted.stdout)
            self.assertEqual(record["error"]["code"], "limit")

    def test_frontend_cpp_lifetimes_reach_normal_interpreter_source_entry(self) -> None:
        for source in ("main.cpp", "member_partial.cpp", "array_partial.cpp", "transfers.cpp",
                       "exception_object.cpp", "pointer_catch.cpp", "catch_all.cpp"):
            with self.subTest(source=source):
                self.result(self.invoke(["run", "--mode", "interpret", "--json", source],
                                        LIFETIME_FIXTURES), 42)

    def test_frontend_lifetime_project_default_keeps_the_same_rethrow_path(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-lifetimes-") as directory:
            project = Path(directory) / "project"
            shutil.copytree(LIFETIME_FIXTURES, project)
            self.result(self.invoke(["run", "--json"], project), 42)

    def test_uncaught_exception_preserves_throw_location_and_cleanup_output(self) -> None:
        execution = self.invoke(["run", "--mode", "interpret", "--json", "uncaught.cpp"],
                                LIFETIME_FIXTURES)
        self.assertNotEqual(execution.returncode, 0)
        record = json.loads(execution.stdout)
        self.assertEqual(record["error"]["code"], "uncaught_exception")
        self.assertEqual(record["error"]["location"]["line"], 7)
        self.assertEqual(record["stdout"], "D")

    def test_exception_during_unwind_reports_interpreted_termination(self) -> None:
        for source in ("double_throw.cpp", "noexcept.cpp"):
            with self.subTest(source=source):
                execution = self.invoke(["run", "--mode", "interpret", "--json", source],
                                        LIFETIME_FIXTURES)
                self.assertNotEqual(execution.returncode, 0)
                self.assertEqual(json.loads(execution.stdout)["error"]["code"], "terminated")

    def test_cpp2_translation_and_program_argv_limits(self) -> None:
        self.result(self.invoke(["run", "--mode", "interpret", "--json", "answer.cpp2"], FIXTURES), 42)
        self.rejected(self.invoke(["run", "--mode", "interpret", "--json", "main.cpp", "--", "argv"], FIXTURES), "KIND:VALUE")
        self.rejected(self.invoke(["tool", "eval", "--mode", "interpret", "--project", "--json", "6 * 7"], FIXTURES), "project")
        self.rejected(self.invoke(["tool", "eval", "--mode", "interpret", "--type", "--json", "6 * 7"], FIXTURES), "type-only")

    def test_plain_c_and_existing_native_c_standard_reach_real_c_lowering(self) -> None:
        self.result(self.invoke(["run", "--mode", "interpret", "--json", "plain.c"], FIXTURES), 42)
        with tempfile.TemporaryDirectory(prefix="cx-interpret-c-project-") as directory:
            project = Path(directory) / "project"
            shutil.copytree(C_FIXTURES, project)
            self.result(self.invoke(["run", "--json"], project), 42)

    def test_explicit_scalar_arguments_reach_c_and_cpp_function_entries(self) -> None:
        for source in ("arguments.c", "arguments.cpp"):
            record = self.result(self.invoke(["run", "--mode", "interpret", "--entry", "add", "--json",
                                              source, "--", "i32:20", "i32:22"], FIXTURES), 42)
            self.assertEqual([item["value"] for item in record["arguments"]], [20, 22])
        floating = self.result(self.invoke(["run", "--mode", "interpret", "--entry", "amplify", "--json",
                                            "arguments.c", "--", "f64:1.25"], FIXTURES), 2.5)
        self.assertEqual(floating["arguments"][0]["type"], "f64")
        self.rejected(self.invoke(["run", "--mode", "interpret", "--entry", "add", "--json", "arguments.c",
                                   "--", "i64:20", "i32:22"], FIXTURES), "argument type mismatch")
        self.rejected(self.invoke(["run", "--mode", "interpret", "--entry", "add", "--json", "arguments.c",
                                   "--", "i32:20"], FIXTURES), "argument count mismatch")

    def test_owned_main_argv_preserves_strings_null_cell_and_writes_for_c_and_cpp(self) -> None:
        for source in ("argv.c", "argv.cpp"):
            record = self.result(self.invoke(["run", "--mode", "interpret", "--argv", "--argv0", "demo", "--json",
                source, "--", "A B", "", "-flag", "é"], FIXTURES), 42)
            self.assertEqual(record["argumentMode"], "argv")
            self.assertEqual(record["argc"], 5)
            self.assertEqual(record["argv"], ["demo", "A B", "", "-flag", "é"])
            self.assertEqual(record["stdout"], "demo\nA B\n\n-flag\né\n")
        self.rejected(self.invoke(["run", "--mode", "interpret", "--argv0", "demo", "--json", "argv.c"], FIXTURES),
                      "requires explicit --argv")
        self.rejected(self.invoke(["run", "--mode", "interpret", "--argv", "--json", "main.cpp"], FIXTURES),
                      "fixed (i32, target ptr)")
        self.rejected(self.invoke(["run", "--mode", "compile", "--argv", "--json", "argv.c"], FIXTURES),
                      "require interpret mode")

    def test_owned_main_argv_reaches_the_normal_single_c_project_entry(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-c-argv-") as directory:
            project = Path(directory) / "project"
            shutil.copytree(C_FIXTURES, project)
            (project / "main.c").write_text((FIXTURES / "argv.c").read_text(encoding="utf-8"), encoding="utf-8")
            record = self.result(self.invoke(["run", "--argv", "--argv0", "demo", "--json", "--",
                "A B", "", "-flag", "é"], project), 42)
            self.assertEqual(record["argv"], ["demo", "A B", "", "-flag", "é"])
            self.assertEqual(record["stdout"], "demo\nA B\n\n-flag\né\n")

    def test_compile_default_and_explicit_compile_do_not_accept_interpreter_only_flags(self) -> None:
        self.rejected(self.invoke(["run", "--mode", "compile", "--max-steps", "1", "--json", "main.cpp"], FIXTURES),
                      "require interpret mode")
        with tempfile.TemporaryDirectory(prefix="cx-run-default-") as directory:
            cwd = Path(directory)
            (cwd / "plain.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
            self.rejected(self.invoke(["run", "--max-steps", "1", "--json", "plain.cpp"], cwd), "require interpret mode")

    def test_project_multiple_native_units_reach_the_real_interpreter(self) -> None:
        for suffix in ("c", "cpp"):
            with self.subTest(language=suffix), tempfile.TemporaryDirectory(prefix="cx-interpret-multiple-") as directory:
                cwd = Path(directory)
                (cwd / f"main.{suffix}").write_text(
                    "int answer(void); int main(void) { return answer(); }\n", encoding="utf-8")
                (cwd / f"other.{suffix}").write_text("int answer(void) { return 42; }\n", encoding="utf-8")
                (cwd / "cx.toml").write_text(
                    '[package]\nname = "multi"\ncpp = 23\n'
                    '[execution]\nmode = "interpret"\n'
                    '[native]\nkind = "app"\n'
                    f'sources = ["main.{suffix}", "other.{suffix}"]\n', encoding="utf-8")
                self.result(self.invoke(["run", "--json"], cwd), 42)
                self.result(self.invoke(["run", "--mode", "interpret", "--json"], cwd), 42)

    def test_multisource_entry_source_only_selects_primary_and_argv_name(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-primary-") as directory:
            cwd = Path(directory)
            (cwd / "main.cpp").write_text(
                "int answer(); int main(int argc,char** argv) {"
                "return argc==1 && argv[0][0]=='m' ? answer() : 1;}\n", encoding="utf-8")
            (cwd / "other.cpp").write_text("int answer() { return 42; }\n", encoding="utf-8")
            (cwd / "cx.toml").write_text(
                '[package]\nname = "multi-primary"\ncpp = 23\n'
                '[execution]\nmode = "interpret"\nsource = "main.cpp"\n'
                '[native]\nkind = "app"\nsources = ["other.cpp", "main.cpp"]\n', encoding="utf-8")
            result = self.result(self.invoke(["run", "--argv", "--json"], cwd), 42)
            self.assertEqual(result["argv"], ["main.cpp"])

    def test_multisource_mixed_language_and_distinct_frontend_settings_are_explicit(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-multi-options-") as directory:
            cwd = Path(directory)
            (cwd / "main.cpp").write_text("int main(){return 42;}\n", encoding="utf-8")
            (cwd / "other.c").write_text("int answer(void){return 42;}\n", encoding="utf-8")
            manifest = cwd / "cx.toml"
            common = '[package]\nname = "multi-options"\ncpp = 23\n[execution]\nmode = "interpret"\n'
            manifest.write_text(common +
                '[native]\nkind = "app"\nsources = ["main.cpp", "other.c"]\n', encoding="utf-8")
            self.rejected(self.invoke(["run", "--json"], cwd), "mixed C and C++")
            (cwd / "other.cpp").write_text("int answer(){return 42;}\n", encoding="utf-8")
            manifest.write_text(common +
                '[native]\nkind = "app"\nsources = ["main.cpp", "other.cpp"]\n'
                '[native.perFile."other.cpp"]\ndefines = ["ONLY_OTHER=1"]\n', encoding="utf-8")
            self.rejected(self.invoke(["run", "--json"], cwd), "same per-file frontend settings")


    def test_native_module_project_reaches_real_frontend_boundary(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-modules-") as directory:
            cwd = Path(directory)
            (cwd / "math.cppm").write_text("export module local.math;\nexport int answer(){return 42;}\n", encoding="utf-8")
            (cwd / "main.cpp").write_text("import local.math;\nint main(){return answer();}\n", encoding="utf-8")
            (cwd / "cx.toml").write_text(
                '[package]\nname = "module-boundary"\ncpp = 23\n'
                '[execution]\nmode = "interpret"\nsource = "math.cppm"\n'
                '[native]\nkind = "app"\nmodules = true\nsources = ["main.cpp", "math.cppm"]\n'
                '[native.module-interfaces]\n"math.cppm" = "PUBLIC"\n', encoding="utf-8")
            execution = self.invoke(["run", "--json"], cwd)
            self.assertNotEqual(execution.returncode, 0)
            error = json.loads(execution.stdout)["error"]
            self.assertEqual(error["code"], "unsupported")
            self.assertEqual(error["phase"], "module")
            self.assertEqual(error["feature"], "module-interface")
            self.assertEqual(error["module"]["name"], "local.math")
            self.assertIsNone(error["module"]["identity"])
            self.assertTrue(error["translationUnit"].endswith("math.cppm"))
            self.assertEqual(error["location"]["line"], 1)

    def test_import_std_is_not_rewritten_to_a_header(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-import-std-") as directory:
            cwd = Path(directory)
            (cwd / "main.cpp").write_text("import std;\nint main(){return 42;}\n", encoding="utf-8")
            (cwd / "cx.toml").write_text(
                '[package]\nname = "std-boundary"\ncpp = 23\n'
                '[execution]\nmode = "interpret"\n'
                '[native]\nkind = "app"\nmodules = true\nsources = ["main.cpp"]\n', encoding="utf-8")
            execution = self.invoke(["run", "--json"], cwd)
            self.assertNotEqual(execution.returncode, 0)
            error = json.loads(execution.stdout)["error"]
            self.assertEqual(error["code"], "unsupported")
            self.assertEqual(error["feature"], "standard-library-import")
            self.assertEqual(error["module"]["name"], "std")
            self.assertIsNone(error["module"]["identity"])

    def test_module_intent_does_not_alter_plain_tu_language(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-plain-module-intent-") as directory:
            cwd = Path(directory)
            (cwd / "main.cpp").write_text("int answer(); int main(){return answer();}\n", encoding="utf-8")
            (cwd / "answer.cpp").write_text("int answer(){return 42;}\n", encoding="utf-8")
            (cwd / "cx.toml").write_text(
                '[package]\nname = "plain-intent"\ncpp = 23\n'
                '[execution]\nmode = "interpret"\n'
                '[native]\nkind = "app"\nmodules = true\nsources = ["main.cpp", "answer.cpp"]\n', encoding="utf-8")
            self.result(self.invoke(["run", "--json"], cwd), 42)


    def test_actual_cxc_workspace_interpreter_packet_package(self) -> None:
        if self.cxc_source_root is None:
            self.skipTest("explicit --cxc-source-root is required for the SDK workspace example")
        record = self.result(self.invoke(["run", "-p", "cxc-interpreter-packet", "--json"],
                                         self.cxc_source_root), 42)
        self.assertEqual(record["stdout"], "packet sum = 42\n")

    def test_actual_cxc_owned_session_projects_use_cpp_and_cpp2_normal_entries(self) -> None:
        if self.cxc_source_root is None:
            self.skipTest("--cxc-source-root selects the explicit local SDK workspace")
        cpp = self.result(self.invoke(["run", "-p", "cxc-interpreter-owned-session", "--json"],
                                     self.cxc_source_root), 42)
        self.assertEqual(cpp["stdout"], "owned session = 42\n")
        self.result(self.invoke(["run", "-p", "cxc-interpreter-owned-session-cpp2", "--json"],
                                self.cxc_source_root), 42)

    def test_actual_cxc_callbacks_and_owning_function_projects(self) -> None:
        if self.cxc_source_root is None:
            self.skipTest("--cxc-source-root selects the explicit local SDK workspace")
        for package in ("cxc-interpreter-callbacks", "cxc-interpreter-function"):
            with self.subTest(package=package):
                self.result(self.invoke(["run", "-p", package, "--json"], self.cxc_source_root), 42)

    def test_actual_cxc_static_session_has_guarded_initialization_and_exit_close(self) -> None:
        if self.cxc_source_root is None:
            self.skipTest("--cxc-source-root selects the explicit local SDK workspace")
        record = self.result(self.invoke(["run", "-p", "cxc-interpreter-static-session", "--json"],
                                        self.cxc_source_root), 42)
        self.assertEqual(record["stdout"], "static session initialized\nmain sees 42\nstatic session closed\n")

    def test_project_dependency_is_not_silently_omitted(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-interpret-dependency-") as directory:
            cwd = self.project(directory)
            manifest = cwd / "cx.toml"
            manifest.write_text(manifest.read_text(encoding="utf-8") +
                                '\n[dependencies]\nhelper = { path = "../helper" }\n', encoding="utf-8")
            self.rejected(self.invoke(["run", "--json"], cwd), "dependency")

    def test_missing_source_and_working_directory_fail_without_building(self) -> None:
        self.rejected(self.invoke(["run", "--mode", "interpret", "--json", "absent.cpp"], FIXTURES), "source")
        self.rejected(self.invoke(["run", "--mode", "interpret", "--cwd", "absent-directory", "--json", "main.cpp"], FIXTURES),
                      "working directory")


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True)
    parser.add_argument("--cxc", required=True)
    parser.add_argument("--repl", required=True)
    parser.add_argument("--cxc-source-root", help="optional explicit CXC source workspace for SDK consumer cases")
    options = parser.parse_args(argv)
    InterpreterCommands.cx = str(Path(options.cx).resolve())
    InterpreterCommands.cxc = str(Path(options.cxc).resolve())
    InterpreterCommands.repl = str(Path(options.repl).resolve())
    InterpreterCommands.cxc_source_root = Path(options.cxc_source_root).resolve() if options.cxc_source_root else None
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(InterpreterCommands)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())

