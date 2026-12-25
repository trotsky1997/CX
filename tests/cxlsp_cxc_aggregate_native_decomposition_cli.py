#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual aggregate report-local pointer/array decomposition."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_aggregate_native_decomposition_fixture.cpp"


def produce(compiler, source, text, arg, evidence):
    source.write_bytes(text.encode("utf-8"))
    finished = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                               "-std=c++29", f"-DARG={arg}", str(source)],
                              cwd=source.parent, capture_output=True, check=True, timeout=120)
    evidence.write_bytes(finished.stdout)
    evidence.with_suffix(".stderr.txt").write_bytes(finished.stderr)
    report = json.loads(finished.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert (source.parent / report["unit"]).resolve() == source.resolve()
    entities = {item["id"]: item for item in report["entities"]}
    types = {item["id"]: item for item in report["types"]}
    selected = {}
    for name, kind in (("ptr", "pointer"), ("values", "array")):
        declarations = [row for row in report["observations"] if row.get("kind") == "declaration"
                        and entities.get(row.get("entity"), {}).get("name") == name]
        assert len(declarations) == 1, declarations
        observation = declarations[0]
        extent = observation["range"]
        assert text.encode("utf-8")[extent["beginByte"]:extent["endByte"]].decode() == name
        assert (source.parent / extent["file"]).resolve() == source.resolve()
        root = types[observation["declared"]]
        assert root["typeKindName"] == kind
        terminal = types[root["element"]]
        assert terminal["spelling"] == ("int" if arg == "1" else "double")
        if kind == "array":
            assert root["typeAttributes"]["arrayBound"] == 2
        selected[name] = (root, terminal)
    return report, selected


def exercise(executable, root, evidence, text, source, first, second, foreign):
    evidence.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    bindings = {uri: {"version": 7, "text": text}}
    assert all(first[1][name][0]["id"] == second[1][name][0]["id"] for name in ("ptr", "values"))
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    trace = {}

    def request(method, params, error=None):
        result = client.request(method, params, expected_error=error)
        trace.setdefault(method, []).append((params, error if error is not None else result))
        return result

    def current():
        return client.request("typeServer/getSnapshot")

    def unit(report):
        return {"status": "collected", "source": str(source), "sourceText": text,
                "directory": str(root), "report": report}

    def material(units, direct=False, stale=False):
        docs = deepcopy(bindings)
        if stale:
            docs[uri]["text"] = "obsolete buffer"
        before = current()
        reply = request("cx/updateCxcFacts", {"snapshot": before, "directory": str(root),
                        "documents": docs, "report": units if direct else
                        {"format": "cx-compile-facts/1", "units": units}}, -32802 if stale else None)
        if not stale:
            assert reply["accepted"] and reply["snapshot"] > before
            return reply["snapshot"]

    def query(snapshot, index, selected, error=None, material_index=0, omit_material=False):
        for name in ("ptr", "values"):
            declared, terminal = selected[name]
            params = {"snapshot": snapshot, "typeId": declared["id"]}
            if not omit_material:
                params["compilerMaterial"] = material_index
            if index is not None:
                params["compileUnit"] = index
            answer = request("cx/nativeTypeDecomposition", params, error)
            chain_params = {**params, "textDocument": {"uri": uri, "version": 7}}
            chain = request("cx/nativeTypeAliasChain", chain_params, error)
            if error is not None:
                continue
            assert chain["nodes"] == [declared, terminal] and chain["unresolved"] == [], chain
            assert chain["edges"] == [{"from": declared["id"], "to": terminal["id"],
                                       "field": "element", "status": "available"}]
            assert terminal["element"] == 0
            for field in ("snapshot", "compilerMaterial", "compileUnit", "reportUnit", "primaryUri"):
                assert chain.get(field) == answer.get(field)
                assert (field in chain) == (field in answer)
            assert answer["status"] == "available" and answer["kind"] == "cx.native-type-decomposition/1"
            assert answer["snapshot"] == snapshot and answer["compilerMaterial"] == material_index
            if index is not None:
                assert answer["compileUnit"] == index and answer["primaryUri"] == uri
                assert (root / answer["reportUnit"]).resolve() == source.resolve()
            else:
                assert "compileUnit" not in answer
            assert answer["identityPath"] == [declared["id"], terminal["id"]]
            assert answer["underlyingRecord"] == terminal and answer["underlyingTypeId"] == terminal["id"]
            assert len(answer["layers"]) == 1
            layer = answer["layers"][0]
            assert layer["kind"] == declared["typeKindName"] and layer["element"] == terminal["id"]
            assert layer["typeId"] == declared["id"]
            if name == "values":
                assert len(answer["arrayDimensions"]) == 1 and answer["arrayDimensions"][0]["bound"] == 2
            else:
                assert answer["arrayDimensions"] == []

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", **bindings[uri]}})
        a, b = unit(first[0]), unit(second[0])
        initial = material([a, b])
        query(initial, 0, first[1])
        query(initial, 1, second[1])
        for index in (-1, 0.0, 2, "0", True):
            query(initial, index, first[1], -32602)
        query(initial, 0, first[1], -32602, omit_material=True)
        query(initial, None, first[1], -32602)
        swapped = material([b, a])
        query(swapped, 0, second[1])
        query(swapped, 1, first[1])
        query(initial, 0, first[1], -32802)
        nested = deepcopy(a)
        nested["semantic"] = {"status": "collected", "sourceText": text, "report": second[0]}
        snap = material([nested, a])
        query(snap, 0, second[1]); query(snap, 1, first[1])
        for mode in ("stale_primary", "stale_nested", "contradiction", "foreign"):
            row = deepcopy(a)
            if mode == "stale_primary":
                row["sourceText"] = "obsolete primary"
            elif mode == "stale_nested":
                row["semantic"] = {"status": "collected", "sourceText": "obsolete", "report": first[0]}
            elif mode == "contradiction":
                row["inputMaterials"] = [{"state": "file", "path": str(source), "text": "obsolete"},
                                         {"state": "file", "path": str(source), "text": text}]
            else:
                row["report"] = foreign[0]
            snap = material([row, b])
            query(snap, 0, first[1], -32602 if mode == "foreign" else -32802)
            query(snap, 1, second[1])
        material([a, b], stale=True)
        query(snap, 1, second[1])
        direct = material(first[0], direct=True)
        query(direct, None, first[1])
        query(direct, 0, first[1], -32602)
        snap = material([a, b])
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": text + "\n"}]})
        query(snap, 0, first[1], -32802)
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    options = parser.parse_args()
    root = options.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    text = FIXTURE.read_bytes().decode("utf-8")
    source = root / "decomposition.cpp"
    compiler = options.compiler.resolve()
    first = produce(compiler, source, text, "1", root / "native-int.json")
    second = produce(compiler, source, text, "2.5", root / "native-double.json")
    foreign = produce(compiler, root / "foreign.cpp", text, "1", root / "native-foreign.json")
    exercise(options.cxlsp.resolve(), root, root / "cxlsp", text, source, first, second, foreign)
    exercise(options.cxtsp.resolve(), root, root / "cxtsp", text, source, first, second, foreign)
    print("Actual aggregate native pointer/array decomposition RPC PASS")


if __name__ == "__main__":
    main()
