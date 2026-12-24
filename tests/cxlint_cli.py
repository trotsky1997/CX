"""Local CLI unit cases for the native lint backend."""
import argparse
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


class LintTests(unittest.TestCase):
    def run_cx(self, root, *args):
        return subprocess.run([str(self.cx), *map(str, args)], cwd=root,
                              capture_output=True, text=True, encoding="utf-8")

    def test_default_backend_and_rules(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "main.cpp"
            source.write_text("double amount = 5 / 2;  \n", encoding="utf-8")
            result = self.run_cx(tmp, "lint", "--file", source, "--source-only", "--json")
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["engine"], "cxlint")
            self.assertEqual(report["checked"], 1)
            rules = {row["rule"] for row in report["diagnostics"]}
            self.assertIn("cx.style.trailing-whitespace", rules)
            self.assertIn("cx.numeric.integer-division", rules)

    def test_literal_remainder_by_zero(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "main.cpp"
            source.write_text("int remainder = 7 % 00;\n", encoding="utf-8")
            result = self.run_cx(tmp, "lint", "--file", source, "--source-only", "--json")
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["engine"], "cxlint")
            diagnostics = [row for row in report["diagnostics"]
                           if row["rule"] == "cx.numeric.literal-remainder-by-zero"]
            self.assertTrue(diagnostics)
            self.assertEqual(diagnostics[0]["fixes"], [])

    def test_selection_and_preview_apply(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "main.cpp"
            original = b"int main() {  \n  return 0;\n}\n"
            source.write_bytes(original)
            args = ("--file", source, "--source-only", "--checks", "cx.style.trailing-whitespace", "--json")
            result = self.run_cx(tmp, "fix", *args)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertFalse(report["applied"])
            self.assertTrue(report["patch"])
            self.assertTrue(report["diagnostics"][0]["fixes"])
            self.assertEqual(source.read_bytes(), original)
            result = self.run_cx(tmp, "fix", *args, "--apply")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)["applied"])
            self.assertEqual(source.read_bytes(), b"int main() {\n  return 0;\n}\n")

    def test_cxlint_fix_can_format_changed_source_with_cxfmt(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "main.cpp"
            original=b"int main(){  \nreturn 0;\n}\n"
            source.write_bytes(original)
            args=("fix", "--file", source, "--source-only", "--checks", "cx.style.trailing-whitespace", "--format", "--json")
            preview=self.run_cx(tmp,*args)
            self.assertEqual(preview.returncode,0,preview.stderr)
            self.assertTrue(json.loads(preview.stdout)["formatAfterFix"])
            self.assertEqual(source.read_bytes(),original)
            applied=self.run_cx(tmp,*args,"--apply")
            self.assertEqual(applied.returncode,0,applied.stderr)
            self.assertIn(b"    return 0;",source.read_bytes())

    def test_malformed_source_cannot_be_edited(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "main.cpp"
            original = b'int main() { const char* s = "unterminated  '
            source.write_bytes(original)
            result = self.run_cx(tmp, "fix", "--file", source, "--source-only", "--json", "--apply")
            self.assertNotEqual(result.returncode, 0)
            report = json.loads(result.stdout)
            self.assertFalse(report["applied"])
            self.assertEqual(source.read_bytes(), original)

    def test_project_regex_diagnostic_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root / "src").mkdir()
            (root / "src" / "main.cpp").write_text("double x = 5 / 2;  \n", encoding="utf-8")
            (root / "cx.toml").write_text("""[package]
name = "sample"
version = "0.1.0"
cpp = 23
[native]
kind = "app"
sources = ["src/main.cpp"]
[selection.diagnostics]
field = "code"
exclude = [{regex = '^cx[.]style[.]', mode = "search"}]
""", encoding="utf-8")
            result=self.run_cx(root, "lint", "--source-only", "--json")
            self.assertEqual(result.returncode, 0, result.stderr)
            records={row["rule"]: row for row in json.loads(result.stdout)["diagnostics"]}
            self.assertFalse(records["cx.style.trailing-whitespace"]["displaySelection"]["visible"])
            self.assertTrue(records["cx.numeric.integer-division"]["displaySelection"]["visible"])

    def test_project_rule_scopes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src").mkdir()
            (root / "src" / "main.cpp").write_text("double x = 5 / 2;  \n", encoding="utf-8")
            (root / "cx.toml").write_text("""[package]
name = "sample"
version = "0.1.0"
cpp = 23
[native]
kind = "app"
sources = ["src/main.cpp"]
[lint]
severities = [{rule = "cx.numeric.integer-division", source = "src/main.cpp", severity = "error"}]
suppressions = [{rule = "cx.style.trailing-whitespace", source = "src/main.cpp", offset = 0, length = 20, reason = "Generated alignment"}]
""", encoding="utf-8")
            result = self.run_cx(root, "lint", "--source-only", "--json")
            self.assertEqual(result.returncode, 1, result.stderr)
            report = json.loads(result.stdout)
            records = {row["rule"]: row for row in report["diagnostics"]}
            self.assertEqual(records["cx.numeric.integer-division"]["severity"], "error")
            self.assertNotIn("cx.style.trailing-whitespace", records)
            hidden = report["suppressedDiagnostics"]
            self.assertEqual(hidden[0]["suppression"]["reason"], "Generated alignment")

    def test_fix_keeps_structured_project_logs_off_stdout(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "main.cpp"
            source.write_bytes(b"int main(){  \nreturn 0;\n}\n")
            (root / "cx.toml").write_text("""[package]
name = "logging-fix"
version = "0.1.0"
cpp = 23
[native]
kind = "app"
sources = ["main.cpp"]
[logging]
level = "info"
output = "stderr"
format = "json-lines"
""", encoding="utf-8")
            result = self.run_cx(root, "fix", "--file", source, "--source-only", "--apply", "--format", "--json")
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads(result.stdout)
            self.assertTrue(report["applied"])
            self.assertIn(b"    return 0;", source.read_bytes())
            events = [json.loads(line) for line in result.stderr.splitlines() if line.strip()]
            own = [row for row in events if row.get("category") == "cx.command"]
            self.assertEqual([row["message"] for row in own], ["command started", "command finished"])

    def test_rule_listing_and_bad_backend(self):
        with tempfile.TemporaryDirectory() as tmp:
            result = self.run_cx(tmp, "lint", "--list-checks", "--json")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)["rules"])
            result = self.run_cx(tmp, "lint", "--backend", "invalid", "--json")
            self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    args, remaining = parser.parse_known_args()
    LintTests.cx = args.cx.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
