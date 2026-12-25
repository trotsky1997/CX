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
        self.assertEqual(root["imports"][0]["location"]["column"], 1)
        self.assertEqual(root["imports"][0]["location"]["offset"], ROOT_SCHEMA.index("using Child"))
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

    def test_public_reference_docs_and_owned_source_positions(self) -> None:
        source = self.directory / "reference.capnp"
        source.write_text("""@0xbabbccddeeff0012;
struct Item {
    union { missing @0 :Void; value @1 :Text; }
    enum State { initial @0; complete @1; }
    state @2 :State;
}
interface Base @0xbabbccddeeff0013 { read @0 (key :Text) -> (value :Text); }
interface Service @0xbabbccddeeff0014 extends(Base) { reset @0 () -> (ok :Bool); }
""", encoding="utf-8")
        result = self.json_command("capnp", "docs", "--from", str(source), "--json")
        self.assertTrue(result["ok"])
        content = result["content"]
        self.assertIn("## Item.State", content)
        self.assertIn("| 0 | <code>missing</code> | <code>Void</code> | — | Yes | Line 3", content)
        self.assertIn("| 1 | <code>complete</code> | Line 4", content)
        self.assertIn("Extends: <code>Base</code>", content)
        self.assertIn("read @0 (key :Text) -&gt; (value :Text)", content)
        output = self.directory / "reference.md"
        written = self.json_command("capnp", "docs", "--from", str(source), "--out", str(output), "--json")
        self.assertTrue(written["ok"])
        self.assertEqual(output.read_text(encoding="utf-8"), content)
        source.write_text("@0xbabbccddeeff0012; struct Item { value @0 :Missing; }", encoding="utf-8")
        previous = output.read_bytes()
        failure = self.run_cx("interop", "capnp", "docs", "--from", str(source), "--out", str(output), "--json")
        self.assertNotEqual(failure.returncode, 0)
        self.assertEqual(output.read_bytes(), previous)
        self.assertTrue(json.loads(failure.stdout)["diagnostics"])
        print(f"Observed reference_bytes={len(content.encode('utf-8'))} output_equal=1 source_rows=2 preserved_after_error=1", flush=True)

    def test_specialized_schema_drives_real_layout_and_bound_source(self) -> None:
        source = self.directory / "generic.capnp"
        specialized = self.directory / "specialized.capnp"
        source.write_text("@0xded1c0decafef00d; struct Box(T) { value @0 :T; items @1 :List(T); }", encoding="utf-8")
        result = self.json_command("capnp", "specialize", "--from", str(source),
                                   "--generic", "Box", "--as", "TextBox", "--type", "Text",
                                   "--out", str(specialized), "--json")
        self.assertTrue(result["ok"])
        syntax = self.json_command("capnp", "parse", "--from", str(specialized))
        box = syntax["declarations"][0]
        self.assertEqual(box["name"], "TextBox")
        self.assertEqual([f["ordinal"] for f in box["fields"]], [0, 1])
        self.assertEqual(box["fields"][0]["type"]["name"], "Text")
        self.assertEqual(box["fields"][1]["type"]["arguments"][0]["name"], "Text")
        layout = self.json_command("capnp", "layout", "--from", str(specialized))
        self.assertEqual(layout["structures"][0]["name"], "TextBox")
        generated = self.json_command("capnp", "generate-bound", "--from", str(specialized),
                                      "--namespace", "sample", "--json")
        content = generated["content"]
        self.assertIn("struct TextBox", content)
        self.assertIn("std::string value", content)
        self.assertIn("std::vector<std::string> items", content)
        self.assertIn("cx_capnp", content)
        previous = specialized.read_bytes()
        failure = self.run_cx("interop", "capnp", "specialize", "--from", str(source), "--generic", "Missing",
                              "--as", "TextBox", "--type", "Text", "--out", str(specialized), "--json")
        self.assertNotEqual(failure.returncode, 0)
        self.assertEqual(specialized.read_bytes(), previous)
        self.assertTrue(json.loads(failure.stdout)["diagnostics"])
        print(f"Observed specialized_ordinal_fields=2 layout_structures={len(layout['structures'])} bound_bytes={len(content.encode('utf-8'))} preserved_after_error=1", flush=True)

    def test_public_dynamic_wire_and_packed_roundtrip(self) -> None:
        source = self.directory / "typed.capnp"
        source.write_text("""@0xded1c0decafef00d;
enum Mood { calm @0; busy @1; }
struct Child { count @0 :Int32 = -7; }
struct Example {
    id @0 :UInt64;
    title @1 :Text = "untitled";
    items @2 :List(Child);
    bytes @3 :Data;
    mood @4 :Mood = busy;
    union { quiet @5 :Void; active @6 :Bool; }
}
""", encoding="utf-8")
        data = self.directory / "model.json"
        value = {"id": 18446744073709551615, "items": [{"count": -2}, {}],
                 "bytes": [0, 255], "active": True}
        data.write_text(json.dumps(value), encoding="utf-8")
        expected = {"id": 18446744073709551615, "title": "untitled", "items": [{"count": -2}, {"count": -7}],
                    "bytes": [0, 255], "mood": "busy", "active": True}
        counts = []
        frames = []
        for packed in (False, True):
            flags = ["--packed"] if packed else []
            output = self.directory / ("packed.bin" if packed else "unpacked.bin")
            report = self.json_command("capnp", "dynamic-encode", "--from", str(source),
                                       "--data", str(data), "--type", "Example", "--out", str(output), "--json", *flags)
            self.assertEqual(report["packed"], packed)
            frame = output.read_bytes()
            self.assertGreater(len(frame), 0)
            counts.append(len(frame))
            frames.append(frame)
            decoded = self.json_command("capnp", "dynamic-decode", "--from", str(source),
                                        "--data", str(output), "--type", "Example", *flags)
            self.assertEqual(decoded, expected)
            self.assertNotIn("quiet", decoded)
        # Standard segment table independently counts the actual unpacked frame.
        segments = int.from_bytes(frames[0][:4], "little") + 1
        self.assertEqual(segments, 1)
        words = int.from_bytes(frames[0][4:8], "little")
        self.assertEqual(8 + 8 * words, counts[0])
        self.assertNotEqual(frames[0], frames[1])
        output = self.directory / "unpacked.bin"
        old = output.read_bytes()
        invalid = dict(value, items=[{"count": "not an integer"}])
        data.write_text(json.dumps(invalid), encoding="utf-8")
        bad = self.run_cx("interop", "capnp", "dynamic-encode", "--from", str(source), "--data", str(data),
                          "--type", "Example", "--out", str(output))
        self.assertNotEqual(bad.returncode, 0)
        self.assertIn("items", bad.stderr + bad.stdout)
        self.assertIn("count", bad.stderr + bad.stdout)
        self.assertEqual(output.read_bytes(), old)
        print(f"Observed unpacked_bytes={counts[0]} packed_bytes={counts[1]} segments={segments} words={words} exact_uint64=1 defaults=3 nested_items=2 field_path_error=1", flush=True)

    def test_public_scalar_and_nested_pointer_constants(self) -> None:
        source = self.directory / "constants.capnp"
        source.write_text("""@0xbac6e12d57b34091;
enum Color { red @0; blue @1; }
struct Item { count @0 :Int16 = 7; label @1 :Text; color @2 :Color; }
const scalar :UInt16 = 42;
const greeting :Text = "hello";
const bytes :Data = 0x"00ff7e";
const numbers :List(Int16) = [-32768, 0, 32767];
const items :List(Item) = [(count = -2, label = "hi", color = blue), ()];
const invalid :List(UInt8) = [256];
""", encoding="utf-8")
        report = self.json_command("capnp", "constants", "--from", str(source))
        self.assertEqual(report["format"], "cx-capnp-constants/1")
        values = {row["name"]: row for row in report["constants"]}
        self.assertEqual(len(values), 6)
        self.assertEqual(values["scalar"]["resolved"]["bits"], 42)
        self.assertEqual(values["greeting"]["resolvedPointer"]["value"]["bytes"], list(b"hello"))
        self.assertEqual(values["bytes"]["resolvedPointer"]["value"]["bytes"], [0, 255, 126])
        numbers = values["numbers"]["resolvedPointer"]["value"]["elements"]
        self.assertEqual([item["bits"] for item in numbers], [0x8000, 0, 0x7fff])
        items = values["items"]["resolvedPointer"]["value"]["elements"]
        self.assertEqual(len(items), 2)
        self.assertEqual(items[0]["names"], ["count", "label", "color"])
        self.assertEqual(items[0]["elements"][0]["bits"], 0xfffe)
        self.assertEqual(items[0]["elements"][1]["bytes"], list(b"hi"))
        self.assertEqual(items[0]["elements"][2]["bits"], 1)
        self.assertEqual(items[1]["names"], [])
        self.assertTrue(values["invalid"]["diagnostic"])
        self.assertNotIn("resolvedPointer", values["invalid"])
        target = self.directory / "constants.json"
        output = self.run_cx("interop", "capnp", "constants", "--from", str(source), "--out", str(target))
        self.assertEqual(output.returncode, 0, output.stderr)
        self.assertEqual(json.loads(target.read_text(encoding="utf-8")), report)
        print("Observed constants=6 scalar_bits=42 data_bytes=3 list_values=3 struct_items=2 named_fields=3 retained_diagnostic=1 file_equal=1", flush=True)

    def test_public_bounded_annotation_source_roundtrip(self) -> None:
        source = self.directory / "annotations.capnp"
        text = """@0x9000000000000002;
annotation label @0x9000000000000001 (file, struct, field, enum, enumerant) :Text;
$label("file");
struct Box $label("container") {
  value @0 :Text $label(  "payload"  );
  enum State $label("kind") { ready @0 $label; }
}
"""
        source.write_text(text, encoding="utf-8")
        parsed = self.json_command("capnp", "parse", "--from", str(source))
        declaration = parsed["annotationDeclarations"][0]
        self.assertEqual(declaration["name"], "label")
        self.assertEqual(declaration["id"], "0x9000000000000001")
        self.assertEqual(declaration["targets"], ["file", "struct", "field", "enum", "enumerant"])
        self.assertEqual(declaration["type"]["name"], "Text")
        box = parsed["declarations"][0]
        applications = [parsed["annotations"][0], box["annotations"][0],
                        box["fields"][0]["annotations"][0], box["nested"][0]["annotations"][0],
                        box["nested"][0]["enumerators"][0]["annotations"][0]]
        expressions = ['"file"', '"container"', '  "payload"  ', '"kind"', None]
        locations = [i for i in range(len(text)) if text.startswith("$label", i)]
        self.assertEqual(len(locations), 5)
        for annotation, expression, offset in zip(applications, expressions, locations):
            self.assertEqual(annotation.get("expression"), expression)
            self.assertEqual(annotation["location"]["offset"], offset)
            self.assertEqual(annotation["location"]["line"], text[:offset].count("\n") + 1)
        formatted = self.directory / "annotations-formatted.capnp"
        result = self.run_cx("interop", "capnp", "format", "--from", str(source), "--out", str(formatted))
        self.assertEqual(result.returncode, 0, result.stderr)
        canonical = self.json_command("capnp", "parse", "--from", str(formatted))
        canonical_box = canonical["declarations"][0]
        self.assertEqual(canonical_box["fields"][0]["annotations"][0]["expression"], expressions[2])
        self.assertEqual(canonical["annotationDeclarations"][0]["targets"], declaration["targets"])
        previous = formatted.read_bytes()
        source.write_text('@0x9000000000000002; annotation label @0x9000000000000001 (field) :Text; $label("bad target");', encoding="utf-8")
        bad = self.run_cx("interop", "capnp", "format", "--from", str(source), "--out", str(formatted), "--json")
        self.assertNotEqual(bad.returncode, 0)
        self.assertEqual(formatted.read_bytes(), previous)
        self.assertTrue(json.loads(bad.stdout)["diagnostics"])
        print("Observed annotation_targets=5 applications=5 exact_offsets=5 expression_roundtrip=1 error_preserved_output=1", flush=True)

    def test_public_scalar_enum_constant_locations(self) -> None:
        source = self.directory / "scalar.capnp"
        text = """@0x9000000000000002;
enum Mood { calm @0; busy @1; }
const amount :UInt16 = 42;
const signedValue :Int16 = -2;
const selected :Mood = busy;
const unknown :Mood = missing;
"""
        source.write_text(text, encoding="utf-8")
        report = self.json_command("capnp", "constants", "--from", str(source))
        rows = report["constants"]
        self.assertEqual([r["name"] for r in rows], ["amount", "signedValue", "selected", "unknown"])
        self.assertEqual([r["expression"] for r in rows], ["42", "-2", "busy", "missing"])
        for row in rows:
            offset = row["location"]["offset"]
            self.assertEqual(text[offset:offset + len(row["name"])], row["name"])
            self.assertEqual(row["location"]["line"], text[:offset].count("\n") + 1)
        self.assertEqual(rows[0]["resolved"]["bits"], 42)
        self.assertEqual(rows[1]["resolved"]["bits"], 0xfffe)
        self.assertEqual(rows[2]["resolved"]["bits"], 1)
        self.assertEqual(rows[2]["resolved"]["enumName"], "busy")
        self.assertTrue(rows[3]["diagnostic"])
        self.assertNotIn("resolved", rows[3])
        print("Observed scalar_constants=3 enum_ordinal=1 source_positions=4 retained_diagnostic=1", flush=True)

    def test_public_interface_annotation_projection(self) -> None:
        source = self.directory / "annotated-service.capnp"
        text = """@0xbabbccddeeff0012;
annotation label @0xbabbccddeeff0013 (interface) :Text;
interface Base { ping @0 () -> (ok :Bool); }
interface Service @0xbabbccddeeff0014 extends(Base) $label(  "service"  ) {
  read @0 (key :Text) -> (values :List(UInt16));
}
"""
        source.write_text(text, encoding="utf-8")
        report = self.json_command("capnp", "parse", "--from", str(source))
        self.assertEqual(report["annotationDeclarations"][0]["targets"], ["interface"])
        service = report["declarations"][1]
        self.assertEqual(service["kind"], "interface")
        self.assertEqual(service["extends"], ["Base"])
        self.assertEqual(service["id"], "0xbabbccddeeff0014")
        annotation = service["annotations"][0]
        self.assertEqual(annotation["expression"], '  "service"  ')
        self.assertEqual(annotation["location"]["offset"], text.index("$label"))
        method = service["methods"][0]
        self.assertEqual(method["ordinal"], 0)
        self.assertEqual(method["parameters"][0]["type"]["name"], "Text")
        self.assertEqual(method["results"][0]["type"]["arguments"][0]["name"], "UInt16")
        formatted = self.directory / "annotated-service-formatted.capnp"
        format_result = self.run_cx("interop", "capnp", "format", "--from", str(source), "--out", str(formatted))
        self.assertEqual(format_result.returncode, 0, format_result.stderr)
        reparsed = self.json_command("capnp", "parse", "--from", str(formatted))
        self.assertEqual(reparsed["annotationDeclarations"][0]["targets"], ["interface"])
        self.assertEqual(reparsed["declarations"][1]["annotations"][0]["expression"], annotation["expression"])
        print("Observed interface_target=1 interface_kind=1 extends=1 method_ordinal=0 nested_result_type=1 exact_expression_roundtrip=1", flush=True)

    def test_public_linked_bound_source_provenance_and_layout(self) -> None:
        root = self.directory / "linked.capnp"
        root.write_text("""@0xb102030405060708;
using A = import "a.capnp";
using B = import "b.capnp";
struct Item { value @0 :UInt32; }
struct Root {
  items @0 :List(A.Item);
  other @1 :B.Item;
  state @2 :A.State = ready;
  struct Nested { item @0 :Item; }
  nested @3 :Nested;
  union { missing @4 :Void; score @5 :UInt16; }
}
""", encoding="utf-8")
        (self.directory / "a.capnp").write_text("""@0xb102030405060709;
using C = import "c.capnp";
enum State { ready @0; busy @1; }
struct Item {
  state @0 :State;
  children @1 :List(C.Item);
  struct Inner { value @0 :UInt16; }
  inner @2 :Inner;
}
""", encoding="utf-8")
        (self.directory / "b.capnp").write_text("@0xb10203040506070a; struct Item { value @0 :Text; }", encoding="utf-8")
        (self.directory / "c.capnp").write_text("@0xb10203040506070b; struct Item { value @0 :UInt64; }", encoding="utf-8")
        layout = self.json_command("capnp", "layout", "--from", str(root))
        self.assertEqual(layout["fileId"], "0xb102030405060708")
        provenance = {(Path(row["origin"]).name, row["originalName"]): row for row in layout["linkedDeclarations"]}
        self.assertEqual(len(provenance), 8)
        linked = [provenance[(name, "Item")]["linkedName"] for name in ("a.capnp", "b.capnp", "c.capnp")]
        self.assertEqual(len(set(linked + ["Item"])), 4)
        self.assertEqual(provenance[("linked.capnp", "Root.Nested")]["linkedName"], "Root.Nested")
        self.assertEqual(provenance[("a.capnp", "Item.Inner")]["linkedName"], linked[0] + ".Inner")
        self.assertTrue(all(row["location"]["line"] > 0 for row in provenance.values()))
        info = next(item for item in layout["structures"] if item["name"] == "Root")
        self.assertEqual([field["ordinal"] for field in info["fields"]], [0, 1, 2, 3, 4, 5])
        self.assertEqual(info["fields"][1]["typeDeclaration"], linked[1])
        self.assertEqual(info["fields"][2]["typeDeclaration"], provenance[("a.capnp", "State")]["linkedName"])
        self.assertTrue(info["fields"][2]["defaultExplicit"])
        self.assertEqual(info["fields"][2]["defaultBits"], 0)
        self.assertEqual([info["fields"][i]["discriminant"] for i in (4, 5)], [0, 1])
        generated = self.json_command("capnp", "generate-bound", "--from", str(root), "--namespace", "sample", "--json")
        self.assertTrue(generated["ok"])
        content = generated["content"]
        self.assertIn("struct Root", content)
        self.assertIn("std::vector<" + linked[0] + ">", content)
        self.assertIn("enum class " + provenance[("a.capnp", "State")]["linkedName"], content)
        self.assertIn("enum class Which", content)
        repeated = self.json_command("capnp", "generate-bound", "--from", str(root), "--namespace", "sample", "--json")
        self.assertEqual(repeated["content"], content)
        target = self.directory / "linked.hpp"
        report = self.json_command("capnp", "generate-bound", "--from", str(root), "--namespace", "sample", "--out", str(target), "--json")
        self.assertTrue(report["ok"])
        self.assertEqual(target.read_text(encoding="utf-8"), content)
        (self.directory / "c.capnp").unlink()
        old = target.read_bytes()
        failed = self.run_cx("interop", "capnp", "generate-bound", "--from", str(root), "--namespace", "sample", "--out", str(target), "--json")
        self.assertNotEqual(failed.returncode, 0)
        self.assertEqual(target.read_bytes(), old)
        self.assertTrue(json.loads(failed.stdout)["diagnostics"])
        print(f"Observed linked_provenance={len(provenance)} distinct_import_names={len(set(linked))} root_ordinals=6 default=1 discriminants=2 bound_bytes={len(content.encode('utf-8'))} repeat_equal=1 file_equal=1 retained_output=1", flush=True)

    def test_public_imported_interface_request_results_source(self) -> None:
        source = self.directory / "typed-service.capnp"
        source.write_text('@0xaaaaaaaaaaaaaaaa;\nusing Other = import "types.capnp";\ninterface Service { call @0 (items :List(Other.Row)) -> (accepted :Other.Status); }\n', encoding="utf-8")
        (self.directory / "types.capnp").write_text('@0xbbbbbbbbbbbbbbbb; struct Row { value @0 :UInt32; } enum Status { ok @0; rejected @1; }', encoding="utf-8")
        parsed = self.json_command("capnp", "interface", "--from", str(source))
        self.assertEqual(parsed["imports"][0]["alias"], "Other")
        self.assertEqual(parsed["imports"][0]["path"], "types.capnp")
        self.assertEqual(parsed["imports"][0]["location"]["line"], 2)
        method = parsed["methods"][0]
        self.assertEqual(method["ordinal"], 0)
        self.assertEqual(method["parameters"][0]["type"]["arguments"][0]["name"], "Other.Row")
        self.assertEqual(method["results"][0]["type"]["name"], "Other.Status")
        generated = self.json_command("capnp", "generate-interface", "--from", str(source), "--namespace", "sample", "--json")
        content = generated["content"]
        self.assertTrue(generated["ok"])
        self.assertIn("struct CxRpc_Service_call_Request", content)
        self.assertIn("struct CxRpc_Service_call_Results", content)
        self.assertIn("wire_schema", content)
        self.assertIn("cx_capnp", content)
        self.assertIn("bind_call", content)
        self.assertIn("make_service_method", content)
        target = self.directory / "service.hpp"
        report = self.json_command("capnp", "generate-interface", "--from", str(source), "--namespace", "sample",
                                   "--out", str(target), "--json")
        self.assertTrue(report["ok"])
        self.assertEqual(target.read_text(encoding="utf-8"), content)
        old = target.read_bytes()
        source.write_text('@0xaaaaaaaaaaaaaaaa; using Other = import "types.capnp"; interface Service { call @0 (items :List(Other.Missing)) -> (accepted :Other.Status); }', encoding="utf-8")
        failure = self.run_cx("interop", "capnp", "generate-interface", "--from", str(source), "--namespace", "sample",
                              "--out", str(target), "--json")
        self.assertNotEqual(failure.returncode, 0)
        self.assertEqual(target.read_bytes(), old)
        self.assertTrue(json.loads(failure.stdout)["diagnostics"])
        print(f"Observed imported_types=2 method_ordinal=0 request_result_structs=2 generated_bytes={len(content.encode('utf-8'))} real_binding=1 file_equal=1 output_retained=1", flush=True)

    def test_public_generate_module_mode(self) -> None:
        source = self.directory / "module.capnp"
        source.write_text('@0xabcdef1234567801; struct Entry { amount @0 :UInt32; title @1 :Text; values @2 :List(UInt16); }', encoding="utf-8")
        default = self.json_command("capnp", "generate-module", "--from", str(source), "--namespace", "sample::model", "--json")
        standalone = self.json_command("capnp", "generate-module", "--from", str(source), "--namespace", "sample::model",
                                       "--module-mode", "standalone", "--json")
        bound = self.json_command("capnp", "generate-module", "--from", str(source), "--namespace", "sample::model",
                                  "--module-mode", "bound", "--json")
        self.assertEqual(default["content"], standalone["content"])
        self.assertNotEqual(bound["content"], standalone["content"])
        for report in (standalone, bound):
            content = report["content"]
            self.assertTrue(content.startswith("module;\n"))
            declaration = content.index("export module sample.model;")
            self.assertIn("#include", content[:declaration])
            self.assertNotIn("#include", content[declaration:])
            self.assertIn("struct Entry", content[declaration:])
        self.assertIn("cx_capnp", bound["content"])
        self.assertNotIn("cx_capnp", standalone["content"])
        target = self.directory / "entry.cppm"
        output = self.json_command("capnp", "generate-module", "--from", str(source), "--namespace", "sample::model",
                                   "--module-mode", "bound", "--out", str(target), "--json")
        self.assertTrue(output["ok"])
        self.assertEqual(target.read_text(encoding="utf-8"), bound["content"])
        old = target.read_bytes()
        bad = self.run_cx("interop", "capnp", "generate-module", "--from", str(source), "--module-mode", "invalid",
                          "--out", str(target))
        self.assertNotEqual(bad.returncode, 0)
        self.assertEqual(target.read_bytes(), old)
        wrong_operation = self.run_cx("interop", "capnp", "parse", "--from", str(source), "--module-mode", "bound")
        self.assertNotEqual(wrong_operation.returncode, 0)
        print(f"Observed standalone_module_bytes={len(standalone['content'].encode('utf-8'))} bound_module_bytes={len(bound['content'].encode('utf-8'))} default_mode_equal=1 wrong_mode_errors=2 output_equal=1", flush=True)

    def test_public_codegen_index_linear_metadata(self) -> None:
        root = self.directory / "index-root.capnp"
        root.write_text('@0x8000000000000001; using Middle = import "index-middle.capnp"; struct Root { item @0 :Middle.Middle; }', encoding="utf-8")
        (self.directory / "index-middle.capnp").write_text('@0x8000000000000002; using Leaf = import "index-leaf.capnp"; struct Middle { item @0 :Leaf.Leaf; }', encoding="utf-8")
        (self.directory / "index-leaf.capnp").write_text('@0x8000000000000003; struct Leaf { value @0 :UInt32; }', encoding="utf-8")
        report = self.json_command("capnp", "codegen-index", "--from", str(root), "--namespace", "sample")
        self.assertEqual(report["format"], "cx-capnp-codegen-index/1")
        self.assertEqual(Path(report["root"]).name, "index-root.capnp")
        files = report["files"]
        self.assertEqual([Path(row["identity"]).name for row in files], ["index-leaf.capnp", "index-middle.capnp", "index-root.capnp"])
        for row, dependency in zip(files, [None, "index-leaf.capnp", "index-middle.capnp"]):
            self.assertTrue(row["header"].endswith(Path(row["identity"]).name.replace("-", "_").replace(".", "_") + ".hpp"))
            self.assertTrue(row["module"].startswith("sample::"))
            self.assertEqual(row["module"].split("::")[-1] + ".hpp", row["header"])
            self.assertEqual([Path(s).name for s in row["dependencies"]], [] if dependency is None else [dependency])
        self.assertIn("struct Leaf", files[0]["source"])
        self.assertNotIn("diagnostic", files[0])
        for item in files[1:]:
            self.assertIn("external imports are unsupported", item["diagnostic"])
            self.assertNotIn("source", item)
        report_again = self.json_command("capnp", "codegen-index", "--from", str(root), "--namespace", "sample")
        self.assertEqual(report_again, report)
        output = self.directory / "index.json"
        written = self.run_cx("interop", "capnp", "codegen-index", "--from", str(root), "--namespace", "sample", "--out", str(output))
        self.assertEqual(written.returncode, 0, written.stderr)
        self.assertEqual(json.loads(output.read_text(encoding="utf-8")), report)
        old = output.read_bytes()
        (self.directory / "index-leaf.capnp").unlink()
        failed = self.run_cx("interop", "capnp", "codegen-index", "--from", str(root), "--namespace", "sample", "--out", str(output), "--json")
        self.assertNotEqual(failed.returncode, 0)
        self.assertEqual(output.read_bytes(), old)
        print(f"Observed codegen_files=3 topo_edges=2 generated_bytes={len(files[0]['source'].encode('utf-8'))} retained_diagnostics=2 module_header_pairs=3 repeat_equal=1 file_equal=1 preserved_after_error=1", flush=True)

    def test_public_codegen_index_branch_depth_order(self) -> None:
        root = self.directory / "a-root.capnp"
        root.write_text('@0x8000000000000001; using Left = import "b-left.capnp"; using Right = import "c-right.capnp"; struct Root { value @0 :UInt32; }', encoding="utf-8")
        (self.directory / "b-left.capnp").write_text('@0x8000000000000002; using Leaf = import "z-leaf.capnp"; struct Left { value @0 :UInt16; }', encoding="utf-8")
        (self.directory / "c-right.capnp").write_text('@0x8000000000000003; using Leaf = import "y-leaf.capnp"; struct Right { value @0 :Text; }', encoding="utf-8")
        (self.directory / "z-leaf.capnp").write_text('@0x8000000000000004; struct Zed { value @0 :Bool; }', encoding="utf-8")
        (self.directory / "y-leaf.capnp").write_text('@0x8000000000000005; struct Why { value @0 :Int32; }', encoding="utf-8")
        report = self.json_command("capnp", "codegen-index", "--from", str(root), "--namespace", "sample")
        files = report["files"]
        self.assertEqual([Path(row["identity"]).name for row in files],
                         ["y-leaf.capnp", "z-leaf.capnp", "b-left.capnp", "c-right.capnp", "a-root.capnp"])
        self.assertEqual(sum(len(row["dependencies"]) for row in files), 4)
        self.assertTrue(all("source" in row and "diagnostic" not in row for row in files[:2]))
        self.assertTrue(all("diagnostic" in row and "source" not in row for row in files[2:]))
        print(f"Observed codegen_branch_files=5 depth_levels=3 dependency_edges=4 leaf_sources=2 retained_diagnostics=3", flush=True)

    def test_imports_reject_missing_local_target_with_diagnostic(self) -> None:
        (self.directory / "root.capnp").write_text(
            '@0xaaaaaaaaaaaaaaaa;\nusing Missing = import "absent.capnp";\n', encoding="utf-8"
        )
        result = self.run_cx("interop", "capnp", "imports", "--from", "root.capnp")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr or result.stdout)

    def test_interface_rejects_non_interface_document(self) -> None:
        result = self.run_cx("interop", "capnp", "interface", "--from", "root.capnp")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr or result.stdout)


if __name__ == "__main__":
    import sys
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cx", default=CapnpExtendedCliTests.cx)
    args, remaining = parser.parse_known_args()
    CapnpExtendedCliTests.cx = args.cx
    unittest.main(argv=[sys.argv[0], *remaining])
