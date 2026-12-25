#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual nested CXC semantic binding and independent LowIR material."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_primary_material_binding_cli import produce, HEADER

FIXTURE = Path(__file__).parent / "cxc_nested_semantic_binding_fixture.cpp"


def lowir_report(compiler, source, artifact):
    completed = subprocess.run(
        [str(compiler), "--backend=native", "--compile-device=cpu", "-std=c++29",
         "-fsyntax-only", "--compile-facts", str(artifact), str(source)],
        cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    (artifact.parent / "lowir.stderr.txt").write_bytes(completed.stderr)
    report = json.loads(artifact.read_bytes())
    assert report["factsSchema"] == "cxc.lowir-facts.v1"
    assert report["functions"], "current native LowIR has no actual function"
    return report


def exercise(compiler, executable, root, native_tsp):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "primary.cpp"
    header = root / HEADER.name
    current = FIXTURE.read_bytes().decode("utf-8")
    previous = current.replace("double primary = 7.0;", "int primary = 7;")
    assert current != previous
    header_text = HEADER.read_bytes().decode("utf-8")
    old_report, old_ranges, old_inputs = produce(
        compiler, source, header, previous, header_text, root / "native-old.json", "int")
    new_report, new_ranges, new_inputs = produce(
        compiler, source, header, current, header_text, root / "native-current.json", "double")
    lowir = lowir_report(compiler, source, root / "native-current-lowir.json")
    assert old_ranges["independent"] == new_ranges["independent"]
    assert old_ranges["primary"] != new_ranges["primary"]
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

        def entry(report, text, inputs):
            return {"status": "collected", "source": str(source), "compilerSource": str(source),
                    "directory": str(root), "sourceText": text, "inputMaterials": inputs,
                    "report": report}

        def material(unit, text, version, primary=True, marker=None, advisory=False, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": {uri: {"text": text, "version": version},
                                     header_uri: {"text": header_text, "version": 8}},
                       "report": {"format": "cx-compile-facts/1", "units": [unit]}}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot
                assert reply["documents"] == (2 if primary else 1), reply
                matches = [item for item in reply["limitations"] if item["code"] in
                           ("compile_semantic_binding_conflict", "compile_semantic_binding_unavailable")]
                assert [item["code"] for item in matches] == ([marker] if marker else [])
                assert all(item["uri"] == uri for item in matches)
                assert any(item["code"] == "lowir_advisory" for item in reply["limitations"]) is advisory
                return reply["snapshot"]

        def snapshot(doc_uri, version, target, current_snapshot):
            request = {"snapshot": current_snapshot, "textDocument": {"uri": doc_uri, "version": version},
                       "range": target}
            reply = client.request("cx/typeSnapshot", request)
            snapshots.append((request, reply))
            return reply

        def native_type(value):
            return isinstance(value, dict) and value.get("kind") == "cx.native-type/1" and value.get("provider") == "cxc"

        def check(current_snapshot, version, ranges, spelling):
            primary = snapshot(uri, version, ranges["primary"], current_snapshot)
            if spelling is None:
                assert not any(native_type(primary[role]) for role in
                               ("declaredType", "computedType", "expectedType")), primary
                if native_tsp:
                    assert primary["declaredType"] is None, primary
            else:
                assert primary["status"] == "ok" and native_type(primary["declaredType"])
                assert primary["declaredType"]["spelling"] == spelling, primary
            independent = snapshot(header_uri, 8, ranges["independent"], current_snapshot)
            assert independent["status"] == "ok" and native_type(independent["declaredType"])
            assert independent["declaredType"]["spelling"] == "int"

        initial_unit = entry(old_report, previous, old_inputs)
        initial_snapshot = material(initial_unit, previous, 7)
        check(initial_snapshot, 7, old_ranges, "int")
        source.write_bytes(current.encode("utf-8"))
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 9},
                    "contentChanges": [{"text": current}]})
        assert snapshot(uri, 7, old_ranges["primary"], initial_snapshot)["status"] == "staleSnapshot"

        actual_current = entry(lowir, current, new_inputs)
        actual_current["semantic"] = {"status": "collected", "sourceText": current, "report": new_report}
        check(material(actual_current, current, 9, advisory=True), 9, new_ranges, "double")

        # Only the wrapper association is a test-local contradiction: both
        # native editor reports and the genuine current LowIR stay untouched.
        stale = deepcopy(actual_current)
        stale["semantic"] = {"status": "collected", "sourceText": previous, "report": old_report}
        check(material(stale, current, 9, primary=False,
                       marker="compile_semantic_binding_conflict", advisory=True),
              9, new_ranges, None)

        missing = deepcopy(actual_current)
        missing["semantic"].pop("sourceText")
        check(material(missing, current, 9, primary=False,
                       marker="compile_semantic_binding_unavailable", advisory=True),
              9, new_ranges, None)
        invalid = deepcopy(actual_current)
        invalid["semantic"]["sourceText"] = 42
        check(material(invalid, current, 9, primary=False,
                       marker="compile_semantic_binding_unavailable", advisory=True),
              9, new_ranges, None)

        alias = deepcopy(stale)
        alias["report"] = old_report
        check(material(alias, current, 9, primary=False,
                       marker="compile_semantic_binding_conflict"),
              9, new_ranges, None)

        direct = entry(new_report, current, new_inputs)
        current_snapshot = material(direct, current, 9)
        check(current_snapshot, 9, new_ranges, "double")
        old_span = snapshot(uri, 9, old_ranges["primary"], current_snapshot)
        assert not any(native_type(old_span[role]) for role in
                       ("declaredType", "computedType", "expectedType"))

        material(initial_unit, previous, 7, error=-32802)
        check(current_snapshot, 9, new_ranges, "double")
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
    print("Actual nested CXC semantic binding and independent LowIR standalone traces PASS")


if __name__ == "__main__":
    main()
