#!/usr/bin/env python3
"""CLI coverage for Cap'n Proto import graphs and standalone interfaces.

The test harness may provide the native executable with --cx PATH. No build or
execution is performed by this source-writing task; invoking this test later
runs only the supplied local executable against temporary fixture files.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT_SCHEMA = '''@0xaaaaaaaaaaaaaaaa;
using Child = import "child.capnp";

struct Root {
  child @0 :Child.Child;
  nested @1 :UInt32;
  struct Inner {
    value @0 :Text;
  }
}
'''

CHILD_SCHEMA = '''@0xbbbbbbbbbbbbbbbb;
struct Child {
  value @0 :UInt32;
}
'''

INTERFACE_SCHEMA = '''@0xcccccccccccccccc;
interface Service {
  ping @0 (request :Text, count :UInt32) -> (reply :Text);
  nested @1 (item :List(Text)) -> (accepted :Bool);
}
'''


class CapnpExtendedCliTests(unittest.TestCase):
    cx = os.environ.get("CX", "cx")

    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="cx-capnp-")
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        (self.directory / "root.capnp").write_text(ROOT_SCHEMA, encoding="utf-8")
        (self.directory / "child.capnp").write_text(CHILD_SCHEMA, encoding="utf-8")
        (self.directory / "iface.capnp").write_text(INTERFACE_SCHEMA, encoding="utf-8")

    def run_cx(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [self.cx, *args], cwd=self.directory, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False,
        )

    def json_command(self, *args: str) -> dict:
        result = self.run_cx(*args)
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(result.stdout)

    def test_import_graph_resolves_local_import_and_preserves_locations(self) -> None:
        report = self.json_command("capnp", "imports", "--from", "root.capnp")
        self.assertEqual(report["format"], "cx-capnp-imports/1")
        self.assertEqual(Path(report["root"]).name, "root.capnp")
        nodes = report["documents"]
        root = next(node for node in nodes if Path(node["identity"]).name == "root.capnp")
        child = next(node for node in nodes if Path(node["identity"]).name == "child.capnp")
        self.assertEqual(root["imports"][0]["alias"], "Child")
        self.assertEqual(root["imports"][0]["path"], "child.capnp")
        self.assertEqual(root["imports"][0]["target"], child["identity"])
        self.assertEqual(root["imports"][0]["location"]["line"], 2)
        self.assertGreater(root["imports"][0]["location"]["column"], 1)
        root_decl = next(item for item in root["schema"]["declarations"] if item["name"] == "Root")
        self.assertEqual(root_decl["location"]["line"], 4)
        self.assertEqual(root_decl["nested"][0]["name"], "Inner")
        self.assertEqual(root_decl["nested"][0]["location"]["line"], 7)
        self.assertEqual(child["schema"]["declarations"][0]["name"], "Child")

    def test_imported_types_drive_layout_and_bound_generation(self) -> None:
        report = self.json_command("capnp", "layout", "--from", "root.capnp")
        self.assertEqual(report["format"], "cx-capnp-layout/1")
        names = [entry["name"] for entry in report["structures"]]
        self.assertIn("Root", names)
        self.assertTrue(any(Path(entry["origin"]).name == "child.capnp" for entry in report["linkedDeclarations"]))
        generated = self.json_command("capnp", "generate-bound", "--from", "root.capnp", "--namespace", "sample", "--json")
        self.assertTrue(generated["ok"])
        self.assertIn("struct Root", generated["content"])

    def test_interface_report_has_methods_parameters_and_positions(self) -> None:
        report = self.json_command("capnp", "interface", "--from", "iface.capnp")
        self.assertEqual(report["format"], "cx-capnp-interface/1")
        declaration = report
        self.assertEqual(declaration["name"], "Service")
        self.assertEqual(declaration["location"]["line"], 2)
        self.assertEqual([method["name"] for method in declaration["methods"]], ["ping", "nested"])
        ping = declaration["methods"][0]
        self.assertEqual(ping["ordinal"], 0)
        self.assertEqual([p["name"] for p in ping["parameters"]], ["request", "count"])
        self.assertEqual([p["name"] for p in ping["results"]], ["reply"])
        self.assertEqual(ping["location"]["line"], 3)
        self.assertEqual(ping["parameters"][0]["location"]["line"], 3)
        self.assertGreater(ping["parameters"][0]["location"]["column"], 1)
        self.assertEqual(declaration["methods"][1]["parameters"][0]["type"]["arguments"][0]["name"], "Text")

    def test_imported_interface_uses_real_bound_types(self) -> None:
        (self.directory / "imported.capnp").write_text('@0xdddddddddddddddd; using Other = import "child.capnp"; interface Service { call @0 (items :List(Other.Child)) -> (value :Other.Child); }', encoding="utf-8")
        interface=self.json_command("capnp","interface","--from","imported.capnp")
        self.assertEqual(interface["imports"][0]["alias"],"Other")
        generated=self.json_command("capnp","generate-interface","--from","imported.capnp","--namespace","sample","--json")
        self.assertIn("bind_call",generated["content"])
        self.assertIn("wire_schema",generated["content"])

    def test_parse_layout_generate_and_bound_generation_remain_available(self) -> None:
        parsed = self.json_command("capnp", "parse", "--from", "root.capnp")
        self.assertEqual(parsed["format"], "cx-capnp-schema/1")
        self.assertEqual(parsed["declarations"][0]["name"], "Root")
        self.assertEqual(parsed["imports"][0]["alias"], "Child")

        layout = self.json_command("capnp", "layout", "--from", "child.capnp")
        self.assertEqual(layout["format"], "cx-capnp-layout/1")
        self.assertEqual(layout["structures"][0]["name"], "Child")

        generated = self.json_command("capnp", "generate", "--from", "child.capnp", "--namespace", "sample", "--json")
        self.assertTrue(generated["ok"])
        self.assertIn("sample", generated["content"])

        bound = self.json_command("capnp", "generate-bound", "--from", "child.capnp", "--namespace", "sample", "--json")
        self.assertTrue(bound["ok"])
        self.assertEqual(bound["operation"], "generate-bound")
        self.assertTrue(bound["content"])

        rpc = self.json_command("capnp", "generate-interface", "--from", "iface.capnp", "--namespace", "sample", "--json")
        self.assertTrue(rpc["ok"])
        self.assertIn("bind_ping", rpc["content"])
        self.assertIn("make_service_method", rpc["content"])

    def test_imports_reject_missing_local_target_with_diagnostic(self) -> None:
        (self.directory / "root.capnp").write_text(
            '@0xaaaaaaaaaaaaaaaa;\nusing Missing = import "absent.capnp";\n', encoding="utf-8"
        )
        result = self.run_cx("capnp", "imports", "--from", "root.capnp")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr or result.stdout)

    def test_interface_rejects_non_interface_document(self) -> None:
        result = self.run_cx("capnp", "interface", "--from", "root.capnp")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr or result.stdout)


if __name__ == "__main__":
    import sys
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cx", default=CapnpExtendedCliTests.cx)
    args, remaining = parser.parse_known_args()
    CapnpExtendedCliTests.cx = args.cx
    unittest.main(argv=[sys.argv[0], *remaining])
