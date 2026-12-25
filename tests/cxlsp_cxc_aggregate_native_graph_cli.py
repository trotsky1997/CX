#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC report-local graph selection in an imported compile aggregate."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_aggregate_native_graph_fixture.cpp"


def produce(compiler, source, text, arg, evidence):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         f"-DARG={arg}", str(source)],
        cwd=source.parent, capture_output=True, check=True, timeout=120)
    evidence.write_bytes(completed.stdout)
    evidence.with_suffix(".stderr.txt").write_bytes(completed.stderr)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert (source.parent / report["unit"]).resolve() == source.resolve()
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    selected = [row for row in report["observations"]
                if row.get("kind") == "declaration" and
                entities.get(row.get("entity"), {}).get("name") == "item"]
    assert len(selected) == 1, selected
    row = selected[0]
    physical = row["range"]
    assert row["extent"] == "byte-range"
    assert (source.parent / physical["file"]).resolve() == source.resolve()
    assert text.encode("utf-8")[physical["beginByte"]:physical["endByte"]] == b"item"
    observed = types[row["declared"]]
    assert observed["spelling"] == ("int" if arg == "1" else "double"), observed
    return report, observed


def exercise(executable, root, evidence, source, text, a, b, foreign):
    evidence.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    bindings = {uri: {"text": text, "version": 7}}
    first, first_type = a
    second, second_type = b
    assert first_type["id"] == second_type["id"]  # actual report-local collision
    assert first_type != second_type
    function_ids = [[row["id"] for row in report["types"] if row.get("typeKindName") == "function"]
                    for report in (first, second)]
    assert len(function_ids[0]) == 1 and function_ids[0] == function_ids[1], function_ids
    identity = first_type["id"]
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    recorded = {}

    def request(method, params, error=None):
        reply = client.request(method, params, expected_error=error)
        recorded.setdefault(method, []).append((params, error if error is not None else reply))
        return reply

    def unit(report, source_text=text, filename=source):
        return {"status": "collected", "source": str(filename), "directory": str(root),
                "sourceText": source_text, "report": report}

    def material(units, current_bindings=bindings, error=None, direct=False):
        snapshot = client.request("typeServer/getSnapshot")
        report = units if direct else {"format": "cx-compile-facts/1", "units": units}
        reply = request("cx/updateCxcFacts", {"snapshot": snapshot, "directory": str(root),
                        "report": report, "documents": current_bindings}, error)
        if error is None:
            assert reply["accepted"] and reply["snapshot"] > snapshot
            assert reply["snapshot"] == client.request("typeServer/getSnapshot")
            return reply["snapshot"]

    def actual_use_rows(report, root_id):
        # Exact fixture: one function uses the selected ID as return and
        # parameter, and seven native observation roles refer to that ID.
        # Preserve raw record ownership and field/index identity.
        functions = [(i, row) for i, row in enumerate(report["types"])
                     if row.get("typeKindName") == "function"]
        assert len(functions) == 1, functions
        i, function = functions[0]
        assert function["element"] == root_id and function["parameters"] == [root_id], function
        matches = [
            {"table": "types", "rowIndex": i, "field": "element",
             "record": function, "typeId": root_id},
            {"table": "types", "rowIndex": i, "field": "parameters", "index": 0,
             "record": function, "typeId": root_id},
        ]
        observed = []
        for i, row in enumerate(report["observations"]):
            for role in ("computed", "declared", "expected"):
                if row.get(role) == root_id:
                    observed.append({"table": "observations", "rowIndex": i, "field": role,
                                     "record": row, "typeId": root_id})
        assert len(observed) == 7, observed
        return matches + observed

    def uses(params, selected_graph, expected_type, error):
        reply = request("cx/nativeTypeUses", params, error)
        if error is not None:
            return
        report = first if expected_type == first_type else second
        expected = actual_use_rows(report, params["typeId"])
        assert reply["kind"] == "cx.native-type-uses/1" and reply["status"] == "available"
        assert reply["snapshot"] == params["snapshot"] and reply["typeId"] == params["typeId"]
        assert reply["compilerMaterial"] == selected_graph["compilerMaterial"]
        for owner in ("compileUnit", "reportUnit", "primaryUri"):
            assert reply.get(owner) == selected_graph.get(owner)
            assert (owner in reply) == (owner in selected_graph)
        assert reply["total"] == 9 and reply["matches"] == expected and reply["truncated"] is False, reply
        for limit in (0, 1, 1000):
            bounded = request("cx/nativeTypeUses", {**params, "maxResults": limit})
            assert bounded["total"] == 9 and bounded["matches"] == expected[:limit], bounded
            assert bounded["truncated"] is (limit < 9)
            for field in ("snapshot", "compilerMaterial", "compileUnit", "reportUnit", "primaryUri", "typeId"):
                assert bounded.get(field) == reply.get(field)
        for invalid in (-1, 1.5, 1001, True):
            request("cx/nativeTypeUses", {**params, "maxResults": invalid}, -32602)

    def callable_signature(params, selected_graph, expected_type, error):
        if error is not None:
            request("cx/nativeCallableSignature", params, error)
            return
        report = first if expected_type == first_type else second
        functions = [row for row in report["types"] if row.get("typeKindName") == "function"]
        assert len(functions) == 1, functions
        function = functions[0]
        assert function["element"] == params["typeId"] and function["parameters"] == [params["typeId"]]
        # The raw native callable type has its own report-local ID. The
        # selected item itself is not a callable.
        unsupported = request("cx/nativeCallableSignature", params)
        assert unsupported["status"] == "unsupported" and unsupported["function"] is None
        signature = request("cx/nativeCallableSignature", {**params, "typeId": function["id"]})
        assert signature["kind"] == "cx.native-callable-signature/1"
        assert signature["status"] == "available" and signature["form"] == "direct"
        assert signature["typeId"] == function["id"] and signature["function"] == function
        assert signature["returnType"]["record"] == expected_type
        assert len(signature["parameters"]) == 1
        parameter = signature["parameters"][0]
        assert parameter["index"] == 0 and parameter["reference"] == expected_type["id"]
        assert parameter["record"] == expected_type and parameter["status"] == "resolved"
        for field in ("snapshot", "compilerMaterial", "compileUnit", "reportUnit", "primaryUri"):
            assert signature.get(field) == selected_graph.get(field)
            assert (field in signature) == (field in selected_graph)

    def graph(snapshot, index=None, expected=None, error=None, material_index=0,
              omit_material=False, type_id=identity):
        params = {"typeId": type_id, "snapshot": snapshot}
        if not omit_material:
            params["compilerMaterial"] = material_index
        if index is not None:
            params["compileUnit"] = index
        reply = request("cx/nativeTypeGraph", params, error)
        if error is None:
            assert reply["kind"] == "cx.native-type-graph/1"
            assert reply["snapshot"] == snapshot and reply["compilerMaterial"] == material_index
            assert reply["typeId"] == type_id and reply["nodes"][0] == expected, reply
            if index is not None:
                assert reply["compileUnit"] == index and reply["primaryUri"] == uri
                assert (root / reply["reportUnit"]).resolve() == source.resolve()
            else:
                assert "compileUnit" not in reply
        uses(params, reply, expected, error)
        callable_signature(params, reply, expected, error)
        return reply

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", **bindings[uri]}})
        ua, ub = unit(first), unit(second)

        snapshot = material([ua, ub])
        graph(snapshot, 0, first_type)
        graph(snapshot, 1, second_type)
        graph(snapshot, error=-32602)
        graph(snapshot, 0, omit_material=True, error=-32602)
        for invalid in (-1, 0.0, "0", 2, True):
            graph(snapshot, invalid, error=-32602)
        graph(snapshot, 0, material_index=-1, error=-32602)
        graph(snapshot, 0, material_index=1, error=-32602)
        graph(snapshot, 0, type_id="unknown-id", error=-32602)


        swapped = material([ub, ua])
        graph(swapped, 0, second_type)
        graph(swapped, 1, first_type)
        graph(snapshot, 0, error=-32802)
        duplicate = material([ua, ua])
        graph(duplicate, 0, first_type)
        graph(duplicate, 1, first_type)

        # Nested actual semantic observations own their report independently.
        # The duplicate raw top-level alias is not a fallback for stale nested
        # primary bytes. All modified fields below are fixture envelopes, not
        # synthetic or modified compiler report bodies.
        nested = deepcopy(ua)
        nested["semantic"] = {"status": "collected", "sourceText": text, "report": second}
        snapshot = material([nested, ua])
        graph(snapshot, 0, second_type)
        graph(snapshot, 1, first_type)
        for mode, expected_error in (("stale_primary", -32802), ("stale_nested", -32802),
                                     ("missing_nested", -32802), ("primary_conflict", -32802),
                                     ("foreign", -32602)):
            control = deepcopy(ua)
            if mode == "stale_primary":
                control["sourceText"] = "obsolete source material"
            elif mode in ("stale_nested", "missing_nested"):
                control["semantic"] = {"status": "collected", "report": first}
                if mode == "stale_nested":
                    control["semantic"]["sourceText"] = "obsolete nested source"
            elif mode == "primary_conflict":
                control["inputMaterials"] = [
                    {"path": str(source), "state": "file", "text": "obsolete observed material"},
                    {"path": str(source), "state": "file", "text": text}]
            elif mode == "foreign":
                control["report"] = foreign[0]  # separate genuine compiler invocation
            snapshot = material([control, ub])
            graph(snapshot, 0, error=expected_error)
            graph(snapshot, 1, second_type)

        stale = deepcopy(bindings)
        stale[uri]["text"] = "not the open buffer"
        material([ua, ub], current_bindings=stale, error=-32802)
        graph(snapshot, 1, second_type)
        # Existing raw-report route remains valid without selecting a unit.
        direct = material(first, direct=True)
        graph(direct, expected=first_type)
        graph(direct, 0, error=-32602)
        newest = material([ua, ub])
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": text + "\n"}]})
        assert client.request("typeServer/getSnapshot") > newest
        graph(newest, 0, error=-32802)
        material([ua, ub], error=-32802)
        for method, pairs in recorded.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "native-graph.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    compiler = args.compiler.resolve()
    a = produce(compiler, source, text, "1", root / "native-int.json")
    b = produce(compiler, source, text, "2.5", root / "native-double.json")
    foreign = produce(compiler, root / "independent.cpp", text, "1", root / "native-foreign.json")
    exercise(args.cxlsp.resolve(), root, root / "cxlsp", source, text, a, b, foreign)
    exercise(args.cxtsp.resolve(), root, root / "cxtsp", source, text, a, b, foreign)
    print("Actual CXC aggregate report-local graph selection and protocol traces PASS")


if __name__ == "__main__":
    main()
