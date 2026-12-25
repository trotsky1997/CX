#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CXC non-primary observed input conflicts, CXLSP/CXTSP."""
import argparse
import json
from pathlib import Path
import subprocess
import traceback

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

TESTS = Path(__file__).parent
PRIMARY = TESTS / "cxc_observed_binding_fixture.cpp"
HEADER = TESTS / "cxc_observed_binding_fixture.hpp"
SIBLING = TESTS / "cxc_observed_binding_independent.hpp"


def produce(compiler, source, header, sibling, source_text, header_text,
            sibling_text, evidence, header_type):
    source.write_bytes(source_text.encode("utf-8"))
    header.write_bytes(header_text.encode("utf-8"))
    sibling.write_bytes(sibling_text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         str(source)], cwd=source.parent,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    expected = {"primary": (source, source_text, "int"),
                "observed": (header, header_text, header_type),
                "independent": (sibling, sibling_text, "int")}
    ranges = {}
    for row in report["observations"]:
        if row.get("kind") != "declaration" or row.get("extent") != "byte-range":
            continue
        name = entities.get(row.get("entity"), {}).get("name")
        if name not in expected:
            continue
        file, text, spelling = expected[name]
        assert name not in ranges
        raw = row["range"]
        assert (source.parent / raw["file"]).resolve() == file
        encoded = text.encode("utf-8")
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        assert len(prefix) == text.index(name)
        assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == name
        assert types[row["declared"]]["spelling"] == spelling
        ranges[name] = {"start": point(text, len(prefix)),
                        "end": point(text, len(prefix) + len(name))}
    assert set(ranges) == set(expected)
    # Independently captured real fixture inputs that the actual report
    # observed. Negative controls below only modify their envelope.
    observed_files = {Path(row["file"]).resolve() for row in report["observations"] if row.get("file")}
    inputs = {}
    for name, (file, text, _) in expected.items():
        assert file in observed_files and file.read_bytes().decode("utf-8") == text
        inputs[name] = {"path": str(file), "state": "file", "text": text}
    return report, ranges, inputs


def exercise(compiler, executable, root, native_tsp):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "primary.cpp"
    header = root / HEADER.name
    sibling = root / SIBLING.name
    text = PRIMARY.read_bytes().decode("utf-8")
    current_header = HEADER.read_bytes().decode("utf-8")
    old_header = current_header.replace("double observed = 2.5;", "int observed = 2;")
    assert old_header != current_header
    sibling_text = SIBLING.read_bytes().decode("utf-8")
    a, old_ranges, old_inputs = produce(
        compiler, source, header, sibling, text, old_header, sibling_text, root / "native-old.json", "int")
    b, new_ranges, new_inputs = produce(
        compiler, source, header, sibling, text, current_header, sibling_text, root / "native-current.json", "double")
    assert old_ranges["primary"] == new_ranges["primary"]
    assert old_ranges["independent"] == new_ranges["independent"]
    assert old_ranges["observed"] != new_ranges["observed"]
    assert old_inputs["primary"] == new_inputs["primary"]
    assert old_inputs["independent"] == new_inputs["independent"]
    uri, target, independent = source.as_uri(), header.as_uri(), sibling.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, snapshots = [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        client.send("initialized", {})
        header.write_bytes(old_header.encode("utf-8"))
        for doc, content, version in ((uri, text, 7), (target, old_header, 8),
                                      (independent, sibling_text, 9)):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": doc, "languageId": "cpp", "version": version, "text": content}})

        def unit(report, observed_inputs):
            return {"status": "collected", "source": str(source), "compilerSource": str(source),
                    "directory": str(root), "sourceText": text,
                    "inputMaterials": [new_inputs["primary"], new_inputs["independent"], *observed_inputs],
                    "report": report}

        def material(units, content, version, header_present=True, conflict=False, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": {uri: {"text": text, "version": 7},
                                     target: {"text": content, "version": version},
                                     independent: {"text": sibling_text, "version": 9}},
                       "report": {"format": "cx-compile-facts/1", "units": units}}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot
                assert reply["documents"] == (3 if header_present else 2), reply
                conflicts = [item for item in reply["limitations"]
                             if item["code"] == "compile_observed_binding_conflict"]
                assert bool(conflicts) is conflict and all(item["uri"] == target for item in conflicts), reply
                assert not any(item["code"] == "compile_primary_binding_conflict" for item in reply["limitations"])
                return reply["snapshot"]

        def snapshot(doc, version, target_range, current_snapshot):
            request = {"snapshot": current_snapshot, "textDocument": {"uri": doc, "version": version},
                       "range": target_range}
            reply = client.request("cx/typeSnapshot", request)
            snapshots.append((request, reply))
            return reply

        def native_type(value):
            return isinstance(value, dict) and value.get("kind") == "cx.native-type/1" and value.get("provider") == "cxc"

        def check(current_snapshot, version, ranges, header_type):
            for doc, doc_version, key, spelling in ((uri, 7, "primary", "int"),
                    (independent, 9, "independent", "int"), (target, version, "observed", header_type)):
                result = snapshot(doc, doc_version, ranges[key], current_snapshot)
                if spelling is None:
                    assert not any(native_type(result[role]) for role in
                                   ("declaredType", "computedType", "expectedType")), result
                    if native_tsp:
                        assert result["declaredType"] is None
                else:
                    assert result["status"] == "ok" and native_type(result["declaredType"])
                    assert result["declaredType"]["spelling"] == spelling, result

        old_input, new_input = old_inputs["observed"], new_inputs["observed"]
        consistent_old = unit(a, [old_input])
        valid = unit(b, [new_input, new_input])
        initial_snapshot = material([consistent_old], old_header, 8)
        check(initial_snapshot, 8, old_ranges, "int")

        # Only the actual header changes; primary and sibling are unchanged.
        header.write_bytes(current_header.encode("utf-8"))
        client.send("textDocument/didChange", {"textDocument": {"uri": target, "version": 10},
                    "contentChanges": [{"text": current_header}]})
        assert snapshot(target, 8, old_ranges["observed"], initial_snapshot)["status"] == "staleSnapshot"

        check(material([valid], current_header, 10), 10, new_ranges, "double")
        check(material([consistent_old], current_header, 10, header_present=False),
              10, new_ranges, None)
        stale_conflict = unit(a, [old_input, new_input])
        check(material([stale_conflict], current_header, 10, header_present=False, conflict=True),
              10, new_ranges, None)

        # Reverse conflicting records, using explicit canonical path alias
        # as a test-local material identity control. A later matching duplicate
        # does not remove the contradiction.
        alias = dict(old_input, path=str(header.parent) + "/alias/../" + header.name)
        reverse_conflict = unit(b, [new_input, alias, new_input])
        check(material([reverse_conflict], current_header, 10, header_present=False, conflict=True),
              10, new_ranges, None)
        check(material([unit(b, [])], current_header, 10, header_present=False),
              10, new_ranges, None)
        snapshot_now = material([stale_conflict, valid], current_header, 10, conflict=True)
        check(snapshot_now, 10, new_ranges, "double")
        historical_span = snapshot(target, 10, old_ranges["observed"], snapshot_now)
        assert not any(native_type(historical_span[role])
                       for role in ("declaredType", "computedType", "expectedType"))
        material([consistent_old], old_header, 8, error=-32802)
        check(snapshot_now, 10, new_ranges, "double")
        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(snapshots, "cx/typeSnapshot")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--cxtsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    failures = []
    for label, executable in (("cxlsp", args.cxlsp), ("cxtsp", args.cxtsp)):
        try:
            exercise(args.compiler.resolve(), executable.resolve(), root / label, label == "cxtsp")
        except Exception:
            traceback.print_exc()
            failures.append(label + ": " + str(root / label))
    if failures:
        raise AssertionError("observed material conflict failed: " + ", ".join(failures))
    print("Actual CXC observed input conflicts and standalone traces PASS")


if __name__ == "__main__":
    main()
