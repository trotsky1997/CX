"""Native Cap'n Proto schema CLI tests using owned temporary files."""
import argparse
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCHEMA = """@0xded1c0decafef00d;
enum Shade { red @0; blue @1; }
struct Sample {
  name @0 :Text;
  count @1 :UInt32 = 7;
  values @2 :List(UInt16);
  shade @3 :Shade;
}
"""


class CapnpCliTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.source = self.root / "sample.capnp"
        self.source.write_text(SCHEMA, encoding="utf-8")

    def tearDown(self):
        self.temp.cleanup()

    def run_cx(self, *args):
        return subprocess.run([str(self.cx), "interop", "capnp", *map(str, args)], cwd=self.root,
                              capture_output=True, text=True, encoding="utf-8")

    def test_parse(self):
        result = self.run_cx("parse", "--from", self.source)
        self.assertEqual(result.returncode, 0, result.stderr)
        doc = json.loads(result.stdout)
        self.assertEqual(doc["fileId"], "0xded1c0decafef00d")
        sample = next(row for row in doc["declarations"] if row["name"] == "Sample")
        self.assertEqual([row["ordinal"] for row in sample["fields"]], [0, 1, 2, 3])
        self.assertEqual(sample["fields"][1]["default"], "7")
        self.assertEqual(sample["fields"][2]["type"]["name"], "List")

    def test_format_roundtrip(self):
        target = self.root / "canonical.capnp"
        result = self.run_cx("format", "--from", self.source, "--out", target)
        self.assertEqual(result.returncode, 0, result.stderr)
        parsed = self.run_cx("parse", "--from", target)
        self.assertEqual(parsed.returncode, 0, parsed.stderr)
        self.assertEqual(json.loads(parsed.stdout)["fileId"], "0xded1c0decafef00d")

    def test_generate_owning_model(self):
        target = self.root / "model.hpp"
        result = self.run_cx("generate", "--from", self.source, "--out", target, "--namespace", "example")
        self.assertEqual(result.returncode, 0, result.stderr)
        content = target.read_text(encoding="utf-8")
        self.assertIn("namespace example", content)
        self.assertIn("Sample", content)
        self.assertIn("std::vector", content)
        self.assertIn("ordinal", content)
        self.assertIn("std::uint32_t count = std::uint32_t{7ULL};", content)

    def test_generate_pointer_default_reports_precise_unsupported_scope(self):
        self.source.write_text('@0xded1c0decafef00d; struct Sample { title @0 :Text = "hello"; }', encoding="utf-8")
        result = self.run_cx("generate", "--from", self.source, "--json")
        self.assertNotEqual(result.returncode, 0)
        diagnostics = json.loads(result.stdout)["diagnostics"]
        self.assertTrue(any("Non-scalar defaults are unsupported" in str(row) for row in diagnostics))
        bound = self.run_cx("generate-bound", "--from", self.source, "--json")
        self.assertEqual(bound.returncode, 0, bound.stderr)
        self.assertIn("hello", json.loads(bound.stdout)["content"])

    def test_generate_named_list_type_resolution(self):
        self.source.write_text("@0xabcdef1234567890; enum Shade { red @0; blue @1; } struct Child { value @0 :UInt32; } struct Parent { shades @0 :List(Shade); groups @1 :List(List(Child)); }", encoding="utf-8")
        target = self.root / "named.hpp"
        result = self.run_cx("generate", "--from", self.source, "--out", target, "--namespace", "example")
        self.assertEqual(result.returncode, 0, result.stderr)
        content = target.read_text(encoding="utf-8")
        self.assertIn("std::vector<Shade> shades{}", content)
        self.assertIn("std::vector<std::vector<Child>> groups{}", content)
        old = target.read_bytes()
        self.source.write_text("@0xabcdef1234567890; struct Parent { items @0 :List(List(Missing)); }", encoding="utf-8")
        failed = self.run_cx("generate", "--from", self.source, "--out", target, "--json")
        self.assertNotEqual(failed.returncode, 0)
        self.assertEqual(target.read_bytes(), old)
        self.assertIn("unsupported or unresolved field type", str(json.loads(failed.stdout)["diagnostics"]))

    def test_specialize_generic(self):
        self.source.write_text("@0xded1c0decafef00d; struct Box(T) { value @0 :T; items @1 :List(T); }", encoding="utf-8")
        target = self.root / "box.capnp"
        result = self.run_cx("specialize", "--from", self.source, "--generic", "Box", "--as", "TextBox", "--type", "Text", "--out", target)
        self.assertEqual(result.returncode, 0, result.stderr)
        parsed = self.run_cx("parse", "--from", target)
        doc = json.loads(parsed.stdout)
        box = doc["declarations"][0]
        self.assertEqual(box["name"], "TextBox")
        self.assertEqual(box["fields"][0]["type"]["name"], "Text")
        self.assertEqual(box["fields"][1]["type"]["arguments"][0]["name"], "Text")
        layout = self.run_cx("layout", "--from", target)
        self.assertEqual(layout.returncode, 0, layout.stderr)

    def test_error_keeps_output(self):
        self.source.write_text("@0xded1c0decafef00d; struct Bad { broken @0 : ; }", encoding="utf-8")
        output = self.root / "model.hpp"
        output.write_bytes(b"previous")
        result = self.run_cx("generate", "--from", self.source, "--out", output, "--json")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(output.read_bytes(), b"previous")
        self.assertTrue(json.loads(result.stdout)["diagnostics"])

    def test_legacy_nonempty_artifact_report_retains_optional_absence(self):
        # Explicit compatibility fixture for the original report shape; not a
        # purported actual current producer response (which also has graph/state).
        target = {"node": "library@1", "component": "library", "package": "local-library",
                  "version": "1", "cpp": 23, "kind": "static", "path": "target/liblocal.a",
                  "configuration": "dev", "role": "target", "target": "linux-x64",
                  "targetTriple": "x86_64-linux-gnu", "sourceKind": "workspace",
                  "sourceDirectory": "packages/library", "workspaceMember": "packages/library",
                  "linkStatus": "linked"}
        host = dict(target, node="codegen@1", component="codegen", package="local-codegen",
                    path="target/codegen", role="host", targetTriple="")
        del host["linkStatus"]
        fixture = {"format": "cx-build-artifacts/1", "workspace": "local workspace",
                   "target": "linux-x64", "targetTriple": "x86_64-linux-gnu",
                   "configuration": "dev", "command": "build", "status": "produced",
                   "ok": True, "artifacts": [target, host]}
        raw = self.root / "legacy-artifacts.json"
        raw.write_text(json.dumps(fixture), encoding="utf-8")
        sizes = []
        for flags in ([], ["--packed"]):
            binary = self.root / ("legacy-packed.bin" if flags else "legacy-unpacked.bin")
            result = self.run_cx("artifacts-encode", "--from", raw, "--out", binary, *flags)
            self.assertEqual(result.returncode, 0, result.stderr)
            sizes.append(binary.stat().st_size)
            decoded = self.run_cx("artifacts-decode", "--from", binary, *flags)
            self.assertEqual(decoded.returncode, 0, decoded.stderr)
            report = json.loads(decoded.stdout)
            self.assertEqual(report, fixture)
            self.assertNotIn("linkStatus", report["artifacts"][1])
            self.assertNotIn("graph", report)
            self.assertTrue(all("state" not in item for item in report["artifacts"]))
        previous = binary.read_bytes()
        invalid = json.loads(json.dumps(fixture))
        invalid["artifacts"][0]["cpp"] = "23"
        del invalid["artifacts"][1]["path"]
        raw.write_text(json.dumps(invalid), encoding="utf-8")
        failed = self.run_cx("artifacts-encode", "--from", raw, "--out", binary, "--packed")
        self.assertNotEqual(failed.returncode, 0)
        self.assertEqual(binary.read_bytes(), previous)
        diagnostic = failed.stderr + failed.stdout
        self.assertIn("cpp", diagnostic)
        self.assertIn("path", diagnostic)
        print(f"Observed legacy_artifacts=2 normal_bytes={sizes[0]} packed_bytes={sizes[1]} optional_absence=3 aggregate_errors=2 retained_output=1", flush=True)

    def test_artifact_binary_roundtrip(self):
        fixture = {"format": "cx-build-artifacts/1", "workspace": "local workspace",
                   "target": "linux-x64", "targetTriple": "x86_64-linux-gnu",
                   "configuration": "dev", "command": "build", "status": "produced",
                   "ok": True, "artifacts": []}
        raw = self.root / "artifacts.json"
        raw.write_text(json.dumps(fixture), encoding="utf-8")
        for flags in ([], ["--packed"]):
            binary = self.root / "artifacts.bin"
            result = self.run_cx("artifacts-encode", "--from", raw, "--out", binary, *flags)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = self.run_cx("artifacts-decode", "--from", binary, *flags)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout), fixture)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, remaining = parser.parse_known_args()
    CapnpCliTests.cx = args.cx.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
