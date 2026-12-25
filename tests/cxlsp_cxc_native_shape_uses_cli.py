#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future dual public opt-in shape relation uses from actual native CXC."""
import argparse
from collections import defaultdict
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_native_expected_context_fixture.cpp"


def produce(compiler, source, text, artifact):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                             "-std=c++29", str(source)],
                            cwd=source.parent, capture_output=True, check=True, timeout=120)
    artifact.write_bytes(result.stdout)
    artifact.with_suffix(".stderr.txt").write_bytes(result.stderr)
    report = json.loads(result.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert Path(report["unit"]).resolve() == source.resolve()
    shape = report["typeShapeQueries"]
    assert shape["requested"] == shape["device"] == "cpu" and shape["status"] == "computed"
    ids = {row["id"] for row in report["types"]}
    points = {(row["line"], row["column"]) for row in report["observations"]
              if Path(row["file"]).resolve() == source.resolve()}
    rows = shape["rows"]
    assert rows and {"computed-declared", "computed-expected"} <= {row["context"] for row in rows}
    for row in rows:
        assert row["extent"] == "point" and "range" not in row
        assert Path(row["file"]).resolve() == source.resolve()
        assert (row["line"], row["column"]) in points
        line = text.splitlines()[row["line"] - 1]
        assert 1 <= row["column"] <= len(line.encode("utf-8")) + 1
        assert row["sourceTypeId"] in ids and row["targetTypeId"] in ids
    return report


def matches(report, ident):
    """Independent reference projection for actual integer-only producer rows."""
    result = []

    def emit(table, index, row, field, value, parameter=None):
        if type(value) is int and value == ident:
            item = {"table": table, "rowIndex": index, "record": row, "field": field, "typeId": ident}
            if parameter is not None:
                item["index"] = parameter
            result.append(item)

    for table in ("types", "entities", "occurrences", "observations"):
        for index, row in enumerate(report.get(table, [])):
            if table == "types":
                for field in ("element", "owner"):
                    emit(table, index, row, field, row.get(field))
                for position, value in enumerate(row.get("parameters", [])):
                    assert type(value) is int
                    emit(table, index, row, "parameters", value, position)
            else:
                for field in ("type", "computed", "declared", "expected"):
                    emit(table, index, row, field, row.get(field))
                call = row.get("callContext", {})
                emit(table, index, row, "callContext.returnType", call.get("returnType"))
                for position, parameter in enumerate(call.get("parameters", [])):
                    emit(table, index, row, "callContext.parameters.type", parameter["type"], position)
    return result


def shapes(report, ident):
    stage = report.get("typeShapeQueries", {})
    if stage.get("status") != "computed":
        return []
    return [{"table": "typeShapeQueries.rows", "rowIndex": index, "record": row,
             "field": field, "typeId": ident}
            for index, row in enumerate(stage["rows"])
            for field in ("sourceTypeId", "targetTypeId") if row[field] == ident]


def exercise(compiler, executable, root, source, text, original):
    root.mkdir(parents=True, exist_ok=True)
    source.write_bytes(text.encode("utf-8"))
    uri = source.as_uri()
    client = InstrumentedClient(executable, source.parent, root / "rpc.jsonl")
    trace = defaultdict(list)

    def request(method, params, error=None):
        answer = client.request(method, params, expected_error=error)
        trace[method].append((params, error if error is not None else answer))
        return answer

    def unit(report, content):
        return {"status": "collected", "source": str(source), "directory": str(source.parent),
                "sourceText": content, "report": report}

    def material(report, content, version, error=None, units=None):
        snapshot = client.request("typeServer/getSnapshot")
        body = {"snapshot": snapshot, "directory": str(source.parent),
                "documents": {uri: {"text": content, "version": version}},
                "report": report if units is None else {"format": "cx-compile-facts/1", "units": units}}
        reply = request("cx/updateCxcFacts", body, error)
        if error is None:
            assert reply["accepted"] and reply["snapshot"] > snapshot, reply
            return reply["snapshot"]

    def params(snapshot, ident, aggregate=False, index=0):
        result = {"snapshot": snapshot, "compilerMaterial": 0, "typeId": ident}
        if aggregate:
            result["compileUnit"] = index
        return result

    ids = sorted({row[field] for row in original["typeShapeQueries"]["rows"]
                  for field in ("sourceTypeId", "targetTypeId")})

    def check(snapshot, report, aggregate=False, index=0, selected_ids=ids):
        for ident in selected_ids:
            base = params(snapshot, ident, aggregate, index)
            default = request("cx/nativeTypeUses", base)
            expected = matches(report, ident)
            assert default["matches"] == expected and default["total"] == len(expected)
            assert "shapeQueryCoverage" not in default
            disabled = request("cx/nativeTypeUses", {**base, "includeShapeQueries": False})
            assert disabled == default
            enabled = request("cx/nativeTypeUses", {**base, "includeShapeQueries": True})
            shape = shapes(report, ident)
            assert enabled["matches"] == expected + shape, enabled
            assert enabled["total"] == len(expected) + len(shape) and not enabled["truncated"]
            if aggregate:
                assert enabled["compileUnit"] == index and enabled["primaryUri"] == uri
                assert Path(enabled["reportUnit"]).resolve() == source.resolve()
            coverage = enabled["shapeQueryCoverage"]
            assert coverage["compatibilityInferred"] is False
            assert coverage["present"] == ("typeShapeQueries" in report)
            stage = report.get("typeShapeQueries", {})
            assert coverage["rowsPresent"] == ("rows" in stage)
            assert coverage["rowsAvailable"] == isinstance(stage.get("rows"), list)
            for field in ("requested", "device", "status"):
                assert (field in coverage) == (field in stage)
                if field in stage:
                    assert coverage[field] == stage[field]
            bounded = request("cx/nativeTypeUses", {**base, "includeShapeQueries": True, "maxResults": 0})
            assert bounded["total"] == enabled["total"] and bounded["matches"] == []
            assert bounded["truncated"] == bool(enabled["total"])
            request("cx/nativeTypeUses", {**base, "includeShapeQueries": 1}, -32602)

    try:
        request("initialize", {"rootUri": source.parent.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                               "version": 7, "text": text}})
        snap = material(original, text, 7)
        check(snap, original)
        snap = material(original, text, 7, units=[unit(original, text), unit(original, "obsolete")])
        check(snap, original, True)
        request("cx/nativeTypeUses", {**params(snap, ids[0], True, 1), "includeShapeQueries": True}, -32802)
        material(original, "contradictory binding", 7, error=-32802)
        check(snap, original, True)

        # Explicit test-local coverage controls preserve real raw rows; the
        # altered stage metadata is not attributed to a compiler invocation.
        unavailable = deepcopy(original)
        unavailable["typeShapeQueries"]["status"] = "unavailable"
        check(material(unavailable, text, 7), unavailable)
        empty = deepcopy(original)
        empty["typeShapeQueries"]["rows"] = []
        check(material(empty, text, 7), empty)
        absent = deepcopy(original)
        absent.pop("typeShapeQueries")
        check(material(absent, text, 7), absent)

        snap = material(original, text, 7)
        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                                              "contentChanges": [{"text": changed}]})
        request("cx/nativeTypeUses", {**params(snap, ids[0]), "includeShapeQueries": True}, -32802)
        material(original, text, 7, error=-32802)
        fresh = produce(compiler, source, changed, root / "native-edited.json")
        fresh_ids = sorted({row[field] for row in fresh["typeShapeQueries"]["rows"]
                            for field in ("sourceTypeId", "targetTypeId")})
        snap = material(fresh, changed, 8)
        check(snap, fresh, selected_ids=fresh_ids)
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "main.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    original = produce(args.compiler.resolve(), source, text, root / "native-original.json")
    for label, binary in (("cxlsp", args.cxlsp), ("cxtsp", args.cxtsp)):
        exercise(args.compiler.resolve(), binary.resolve(), root / label, source, text, original)
    print("Native shape endpoint uses raw dual-client scoped acceptance PASS")


if __name__ == "__main__":
    main()
