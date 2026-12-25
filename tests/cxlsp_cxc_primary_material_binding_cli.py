#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh CXLSP/CXTSP actual native primary compile material binding evidence."""
import argparse
from copy import deepcopy
import json
import re
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

TESTS = Path(__file__).parent
PRIMARY = TESTS / "cxc_primary_binding_fixture.cpp"
HEADER = TESTS / "cxc_primary_binding_fixture.hpp"


def produce(compiler, source, header, source_text, header_text, evidence, spelling):
    source.write_bytes(source_text.encode("utf-8"))
    header.write_bytes(header_text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         str(source)],
        cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    expected = {"primary": (source, source_text, spelling),
                "independent": (header, header_text, "int")}
    ranges = {}
    for row in report["observations"]:
        if row.get("kind") != "declaration" or row.get("extent") != "byte-range":
            continue
        entity = entities.get(row.get("entity"), {})
        name = entity.get("name")
        if name not in expected:
            continue
        file, text, expected_spelling = expected[name]
        assert name not in ranges
        raw = row["range"]
        assert (source.parent / raw["file"]).resolve() == file
        encoded = text.encode("utf-8")
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == name
        assert types[row["declared"]]["spelling"] == expected_spelling
        # Anchor an independently known fixture declaration, not a
        # substring in an include filename or comment.
        declarations = list(re.finditer(
            r"(?m)^(?:inline )?" + re.escape(expected_spelling) +
            r" (" + re.escape(name) + r")\b", text))
        assert len(declarations) == 1, declarations
        assert len(prefix) == declarations[0].start(1)
        ranges[name] = {"start": point(text, len(prefix)),
                        "end": point(text, len(prefix) + len(name))}
    assert set(ranges) == set(expected)
    # Exact fixture-local captured materials for both actual observed local
    # files. Contradiction cases below alter only the envelope, not reports.
    inputs = []
    observed_files = {Path(row["file"]).resolve() for row in report["observations"]
                      if row.get("file")}
    for file, text in ((source, source_text), (header, header_text)):
        assert file in observed_files and file.read_bytes().decode("utf-8") == text
        inputs.append({"path": str(file), "state": "file", "text": text})
    return report, ranges, inputs


def exercise(compiler, executable, root, native_tsp):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "primary.cpp"
    header = root / HEADER.name
    current = PRIMARY.read_bytes().decode("utf-8")
    previous = current.replace("double primary = 7.0;", "int primary = 7;")
    assert previous != current
    header_text = HEADER.read_bytes().decode("utf-8")
    a, range_a, inputs_a = produce(compiler, source, header, previous, header_text,
                                    root / "native-old.json", "int")
    b, range_b, inputs_b = produce(compiler, source, header, current, header_text,
                                    root / "native-current.json", "double")
    assert range_a["independent"] == range_b["independent"]
    assert range_a["primary"] != range_b["primary"]
    uri, header_uri = source.as_uri(), header.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, snapshots = [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        client.send("initialized", {})
        source.write_bytes(previous.encode("utf-8"))
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": previous}})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": header_uri, "languageId": "cpp", "version": 8, "text": header_text}})

        def unit(report, text, inputs):
            return {"status": "collected", "source": str(source), "compilerSource": str(source),
                    "directory": str(root), "sourceText": text,
                    "inputMaterials": inputs, "report": report}

        def material(units, text, version, expected_primary=True, conflict=False, error=None):
            current_snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": current_snapshot, "directory": str(root),
                       "documents": {uri: {"text": text, "version": version},
                                     header_uri: {"text": header_text, "version": 8}},
                       "report": {"format": "cx-compile-facts/1", "units": units}}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > current_snapshot
                assert reply["documents"] == (2 if expected_primary else 1), reply
                conflicts = [item for item in reply["limitations"]
                             if item["code"] == "compile_primary_binding_conflict"]
                assert bool(conflicts) is conflict and all(item["uri"] == uri for item in conflicts), reply
                return reply["snapshot"]

        def snapshot(doc_uri, version, target, current_snapshot):
            request = {"snapshot": current_snapshot, "textDocument": {"uri": doc_uri, "version": version},
                       "range": target}
            reply = client.request("cx/typeSnapshot", request)
            snapshots.append((request, reply))
            return reply

        def native_type(value):
            return isinstance(value, dict) and value.get("kind") == "cx.native-type/1" and value.get("provider") == "cxc"

        def check(current_snapshot, version, ranges, expected_primary):
            primary = snapshot(uri, version, ranges["primary"], current_snapshot)
            if expected_primary is None:
                assert not any(native_type(primary[role]) for role in
                               ("declaredType", "computedType", "expectedType")), primary
                if native_tsp:
                    assert primary["declaredType"] is None
            else:
                assert primary["status"] == "ok" and native_type(primary["declaredType"])
                assert primary["declaredType"]["spelling"] == expected_primary, primary
            independent = snapshot(header_uri, 8, ranges["independent"], current_snapshot)
            assert independent["status"] == "ok" and native_type(independent["declaredType"])
            assert independent["declaredType"]["spelling"] == "int"

        ua, ub = unit(a, previous, inputs_a), unit(b, current, inputs_b)
        original_snapshot = material([ua], previous, 7)
        check(original_snapshot, 7, range_a, "int")

        # The real editor buffer and physical file advance together. The old
        # compiled observations are retained as historical report bytes only.
        source.write_bytes(current.encode("utf-8"))
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 9},
                    "contentChanges": [{"text": current}]})
        assert snapshot(uri, 7, range_a["primary"], original_snapshot)["status"] == "staleSnapshot"
        check(material([ub], current, 9), 9, range_b, "double")
        current_header = next(item for item in inputs_b if item["path"] == str(header))
        assert current_header == next(item for item in inputs_a if item["path"] == str(header))
        old_primary = next(item for item in inputs_a if item["path"] == str(source))
        new_primary = next(item for item in inputs_b if item["path"] == str(source))

        # Genuine old compiler report and actually recorded old source bytes;
        # the current matching observed input may not rebind the stale primary.
        stale_consistent = unit(a, previous, inputs_a)
        check(material([stale_consistent], current, 9, expected_primary=False), 9, range_b, None)
        stale_conflict = unit(a, previous, inputs_b)
        check(material([stale_conflict], current, 9, expected_primary=False, conflict=True),
              9, range_b, None)
        # Reverse contradiction plus a later corroborating duplicate. A
        # matching primary input cannot erase an explicit contradiction.
        reverse = unit(b, current, [new_primary, old_primary, new_primary, current_header])
        check(material([reverse], current, 9, expected_primary=False, conflict=True),
              9, range_b, None)
        check(material([unit(b, current, [current_header])], current, 9), 9, range_b, "double")
        current_snapshot = material([stale_conflict, ub], current, 9, conflict=True)
        check(current_snapshot, 9, range_b, "double")
        old_span = snapshot(uri, 9, range_a["primary"], current_snapshot)
        assert not any(native_type(old_span[role]) for role in ("declaredType", "computedType", "expectedType"))

        material([ua], previous, 7, error=-32802)
        check(current_snapshot, 9, range_b, "double")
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
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), root / "cxlsp", False)
    exercise(args.compiler.resolve(), args.cxtsp.resolve(), root / "cxtsp", True)
    print("Actual CXC primary material source binding and standalone traces PASS")


if __name__ == "__main__":
    main()
