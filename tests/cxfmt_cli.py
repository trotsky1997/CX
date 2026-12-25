#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CXFMT command unit source. No case compiles a project or launches a compiler.

Usage: python tests/cxfmt_cli.py --cx /path/to/cx [--cxfmt /path/to/cxfmt]
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


FIXTURES = Path(__file__).parent / "fixtures" / "cxfmt"
CX = None
CXFMT = None


def apply_edits(source, edits):
    data = source.encode("utf-8")
    result = bytearray()
    previous = 0
    for edit in edits:
        span = edit["range"]
        result += data[previous:span["startByte"]]
        result += edit["newText"].encode("utf-8")
        previous = span["endByte"]
    result += data[previous:]
    return result.decode("utf-8")


class CxfmtCommands(unittest.TestCase):
    def setUp(self):
        self.arena = tempfile.TemporaryDirectory(prefix="cxfmt_cli_")
        self.addCleanup(self.arena.cleanup)
        self.root = Path(self.arena.name) / "project"
        shutil.copytree(FIXTURES / "project", self.root)
        self.empty_tools = Path(self.arena.name) / "no-external-tools"
        self.empty_tools.mkdir()
        self.environment = dict(os.environ, PATH=str(self.empty_tools))

    def call(self, *arguments):
        result = subprocess.run([str(CX), "fmt", *map(str, arguments), "--json"], cwd=self.root,
                                env=self.environment, text=True, encoding="utf-8", capture_output=True, timeout=30)
        try:
            value = json.loads(result.stdout)
        except json.JSONDecodeError:
            self.fail("CXFMT did not return one JSON document: " + result.stdout + result.stderr)
        return result, value

    def file(self, name, text=None):
        file = self.root / name
        if text is not None:
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(text, encoding="utf-8", newline="")
        return file

    def test_default_uses_owned_engine_and_retains_write_behavior(self):
        result, report = self.call("src/main.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(report["backend"], "cxfmt")
        self.assertEqual(report["written"], 1)
        self.assertEqual(self.file("src/main.cpp").read_text(), "int main() {\n    int value = 1;\n    return value;\n}\n")
        self.assertEqual(report["capabilities"]["languages"]["cpp"], "lexical-layout")

    def test_check_is_read_only_and_returns_pending_status(self):
        before = self.file("src/main.cpp").read_bytes()
        result, report = self.call("src/main.cpp", "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(report["status"], "needs-format")
        self.assertEqual(report["written"], 0)
        self.assertEqual(self.file("src/main.cpp").read_bytes(), before)
        self.assertTrue(report["files"][0]["edits"])

    def test_diff_and_edit_preview_share_the_format_result(self):
        source = self.file("src/main.cpp").read_text()
        result, report = self.call("src/main.cpp", "--diff", "--edits")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        row = report["files"][0]
        self.assertTrue(row["diff"].startswith("--- a/src/main.cpp\n+++ b/src/main.cpp\n"))
        self.assertEqual(apply_edits(source, row["edits"]), "int main() {\n    int value = 1;\n    return value;\n}\n")
        self.assertEqual(self.file("src/main.cpp").read_text(), source)

    def test_range_only_edits_selected_physical_line(self):
        source = "int a=1;\nint b=2;\n"
        self.file("src/main.cpp", source)
        result, report = self.call("src/main.cpp", "--start-byte", 9, "--end-byte", 17, "--edits")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        row = report["files"][0]
        self.assertEqual(row["effectiveRange"], {"startByte": 9, "endByte": len(source)})
        self.assertEqual(apply_edits(source, row["edits"]), "int a=1;\nint b = 2;\n")
        self.assertEqual(self.file("src/main.cpp").read_text(), source)

    def test_explicit_zero_byte_point_is_not_whole_file(self):
        source = "int a=1;\nint b=2;\n"
        file = self.file("src/main.cpp", source)
        result, report = self.call("src/main.cpp", "--start-byte", 0, "--end-byte", 0, "--edits")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        row = report["files"][0]
        self.assertEqual(row["effectiveRange"], {"startByte": 0, "endByte": 9})
        self.assertEqual(apply_edits(source, row["edits"]), "int a = 1;\nint b=2;\n")
        self.assertEqual(file.read_text(), source)

    def test_positional_file_list_accepts_interleaved_options(self):
        source = "int x=1;\n"
        first = self.file("src/main.cpp", source)
        second = self.file("src/other.cpp", source)
        result, report = self.call("src/main.cpp", "--edits", "src/other.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        rows = {row["file"]: row for row in report["files"]}
        self.assertEqual(set(rows), {"src/main.cpp", "src/other.cpp"})
        for row in rows.values():
            self.assertEqual(apply_edits(source, row["edits"]), "int x = 1;\n")
        self.assertEqual(first.read_text(), source)
        self.assertEqual(second.read_text(), source)

    def test_cpp2_header_and_module_files_use_owned_frontend(self):
        result, report = self.call("src/typed.cpp2", "src/api.h", "src/module.cppm")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        kinds = {row["file"]: row["kind"] for row in report["files"]}
        self.assertEqual(kinds["src/typed.cpp2"], "cpp2")
        self.assertEqual(kinds["src/module.cppm"], "cpp")
        self.assertIn("answer: (value: int) -> int = {", self.file("src/typed.cpp2").read_text())
        self.assertIn("export module fixture;", self.file("src/module.cppm").read_text())

    def test_macro_comment_and_raw_literal_spelling_survive(self):
        before = (FIXTURES / "cases/comments.input").read_text()
        self.file("src/main.cpp", before)
        result, report = self.call("src/main.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        after = self.file("src/main.cpp").read_text()
        self.assertIn("#define JOIN(a,b) a ## b\n", after)
        self.assertIn("#define VALUE(x) ((x) + 1)\\\n + 0\n", after)
        self.assertIn("VALUE(  1,2 )", after)
        self.assertIn('R"tag(first {\n    literal line  }\n)tag"', after)

    def test_toml_uses_same_engine_without_rewriting_literal_contents(self):
        before = (FIXTURES / "cases/data.input").read_text()
        self.file("data.toml", before)
        result, report = self.call("data.toml")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        after = self.file("data.toml").read_text()
        self.assertIn('name = "CX"  # inline comment', after)
        self.assertIn("'''first\n    significant literal indentation\nlast'''", after)
        self.assertEqual(report["files"][0]["kind"], "toml")

    def test_style_configuration_and_crlf_apply(self):
        self.file(".cxfmt.toml", "[style]\nindent-width = 2\nnewline = 'crlf'\n")
        result, report = self.call("src/main.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.file("src/main.cpp").read_bytes(), b"int main() {\r\n  int value = 1;\r\n  return value;\r\n}\r\n")

    def test_json_is_a_native_token_preserving_language(self):
        before = '{"z":-0.00e+02,"a":[true,{"s":"\\u0061"}]}'
        self.file("data.json", before)
        result, report = self.call("data.json")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        after = self.file("data.json").read_text()
        self.assertIn('"z": -0.00e+02', after)
        self.assertIn('"s": "\\u0061"', after)
        self.assertLess(after.index('"z"'), after.index('"a"'))
        self.assertEqual(report["files"][0]["kind"], "json")
        self.assertEqual(report["files"][0]["backend"], "cxfmt")

    def test_json_syntax_error_preserves_input(self):
        before = '{"x":[1,]}'
        self.file("broken.json", before)
        result, report = self.call("broken.json")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.file("broken.json").read_text(), before)
        self.assertEqual(report["files"][0]["diagnostics"][0]["code"], "json.syntax")

    def test_markdown_formats_only_supported_fence_bodies(self):
        before = 'Keep  prose.\n\n```json\n{"x":1}\n```\n\n```python\nprint( 1 )\n```\nTail.\n'
        self.file("README.md", before)
        result, report = self.call("README.md")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        after = self.file("README.md").read_text()
        self.assertTrue(after.startswith('Keep  prose.\n\n```json\n'))
        self.assertTrue(after.endswith('```python\nprint( 1 )\n```\nTail.\n'))
        self.assertIn('"x": 1', after)
        self.assertEqual(report["files"][0]["kind"], "markdown")
        self.assertEqual(report["files"][0]["backend"], "cxfmt")

    def test_configuration_exclusion_and_generated_selection(self):
        self.file(".cxfmt.toml", "exclude = ['src/main.cpp']\n")
        before = self.file("src/main.cpp").read_bytes()
        result, report = self.call("src/main.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(report["examined"], 0)
        self.assertEqual(report["skipped"][0]["reason"], "configuration-exclude")
        self.assertEqual(self.file("src/main.cpp").read_bytes(), before)
        generated = self.file("build/generated.cpp", "int generated=1;")
        result, report = self.call("build/generated.cpp")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(report["examined"], 0)
        result, report = self.call("build/generated.cpp", "--generated")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(generated.read_text(), "int generated = 1;\n")

    def test_syntax_error_blocks_all_writes_and_has_source_location(self):
        before = self.file("src/main.cpp").read_bytes()
        bad = self.file("src/bad.cpp", 'int broken(){const char*s="open\n}')
        bad_before = bad.read_bytes()
        result, report = self.call("src/main.cpp", "src/bad.cpp")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual(report["written"], 0)
        row = next(item for item in report["files"] if item["file"] == "src/bad.cpp")
        self.assertEqual(row["diagnostics"][0]["code"], "CXFMT103")
        self.assertEqual(row["diagnostics"][0]["line"], 1)
        self.assertEqual(self.file("src/main.cpp").read_bytes(), before)
        self.assertEqual(bad.read_bytes(), bad_before)

    def test_unknown_style_and_unsupported_cpp2_compatibility_are_errors(self):
        self.file(".cxfmt.toml", "[style]\ninclude-order = 'invalid'\n")
        result, report = self.call("src/main.cpp")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual(report["diagnostics"][0]["code"], "CXFMT202")
        self.file(".cxfmt.toml", "")
        result, report = self.call("src/typed.cpp2", "--backend", "clang-format")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual(report["files"][0]["diagnostics"][0]["code"], "CXFMT301")

    def test_standalone_stdin_and_capability_report(self):
        if CXFMT is None:
            self.skipTest("standalone --cxfmt was not supplied")
        result = subprocess.run([str(CXFMT), "--language", "cpp2", "--json"], input="f:()={return 1;}",
                                cwd=self.root, env=self.environment, text=True, encoding="utf-8", capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["text"], "f: () = {\n    return 1;\n}\n")
        capabilities = subprocess.run([str(CXFMT), "--capabilities"], cwd=self.root, env=self.environment,
                                      text=True, encoding="utf-8", capture_output=True, timeout=30)
        self.assertEqual(capabilities.returncode, 0, capabilities.stdout + capabilities.stderr)
        self.assertFalse(json.loads(capabilities.stdout)["semanticParser"])

    def test_standalone_check_does_not_write_and_reports_failure(self):
        if CXFMT is None:
            self.skipTest("standalone --cxfmt was not supplied")
        source = "int x=1;"
        result = subprocess.run([str(CXFMT), "--check", "--json"], input=source, cwd=self.root,
                                env=self.environment, text=True, encoding="utf-8", capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["status"], "needs-format")
        self.assertFalse(report["written"])

    def test_standalone_invalid_utf8_keeps_structured_source_diagnostic(self):
        if CXFMT is None:
            self.skipTest("standalone --cxfmt was not supplied")
        result = subprocess.run([str(CXFMT), "--json"], input=b"\xff", cwd=self.root,
                                env=self.environment, capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["diagnostics"][0]["code"], "CXFMT002")
        self.assertNotIn("text", report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxfmt", type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.absolute()
    CXFMT = options.cxfmt.absolute() if options.cxfmt else None
    unittest.main(argv=[sys.argv[0], *remaining])
