#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC compile material aggregation through fresh CXLSP JSON-RPC."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_aggregate_inlays_fixture.cpp"


def produce(compiler, source, text, first, shared, expected, destination):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                                "-std=c++29", f"-DFIRST={first}", f"-DSHARED={shared}",
                                str(source)], cwd=source.parent,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    destination.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert report["columnUnit"] == "byte"
    rows = report["inlayObservations"]
    assert len(rows) == len(expected), rows
    actual = {}
    for row in rows:
        assert row["extent"] == "point" and row["kind"] == "auto", row
        assert (source.parent / row["file"]).resolve() == source.resolve(), row
        name = row["name"]
        assert name in expected and row["type"] == expected[name], row
        prefix = text[:text.index("auto " + name) + len("auto ")]
        assert row["line"] == prefix.count("\n") + 1, row
        assert row["column"] == len(prefix.rsplit("\n", 1)[-1].encode("utf-8")) + 1, row
        assert name not in actual, rows
        actual[name] = {"line": row["line"] - 1,
                        "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}
    return report, actual


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "aggregate-inlays.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    a, points_a = produce(compiler, source, text, 1, "1",
                          {"first": "int", "shared": "int"}, root / "native-a.json")
    b, points_b = produce(compiler, source, text, 0, "1",
                          {"second": "double", "shared": "int"}, root / "native-b.json")
    c, points_c = produce(compiler, source, text, 1, "2.5",
                          {"first": "int", "shared": "double"}, root / "native-c.json")
    assert points_a == points_c and points_a["shared"] == points_b["shared"]
    points = dict(points_a, **points_b)
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries, resolves = [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {
            "inlayHint": {"resolveSupport": {"properties": ["tooltip"]}}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["inlayHintProvider"]["resolveProvider"] is True
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})

        def unit(report, bytes_text):
            return {"status": "collected", "source": str(source),
                    "sourceText": bytes_text, "directory": str(root), "report": report}

        def material(units, binding_text=text, version=7, error=None):
            current = client.request("typeServer/getSnapshot")
            params = {"snapshot": current, "directory": str(root),
                      "documents": {uri: {"text": binding_text, "version": version}},
                      "report": {"format": "cx-compile-facts/1", "units": units}}
            reply = client.request("cx/updateCxcFacts", params, expected_error=error)
            imports.append((params, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > current, reply
                assert reply["documents"] == 1, reply
                assert any(item["code"] == "compile_facts_snapshot" for item in reply["limitations"]), reply
                return reply["snapshot"]

        def query():
            params = {"textDocument": {"uri": uri},
                      "range": {"start": {"line": 0, "character": 0},
                                "end": {"line": len(text.splitlines()), "character": 0}}}
            reply = client.request("textDocument/inlayHint", params)
            queries.append((params, reply))
            return reply

        def resolve(item, error=None):
            reply = client.request("inlayHint/resolve", item, expected_error=error)
            resolves.append((item, error if error is not None else reply))
            return reply

        def expect(snapshot, expected, version=7):
            # Other observed computed types can have their own non-dedicated
            # extent endings. Restrict this assertion to actual producer points.
            hints = [item for item in query() if item["position"] in points.values()]
            predicted = [{"position": points[name], "label": ": " + typ, "kind": 1,
                          "data": {"uri": uri, "version": version, "snapshot": snapshot}}
                         for name, typ in expected.items()]
            assert len(hints) == len(predicted) and all(item in hints for item in predicted), hints
            for item in predicted:
                assert resolve(item) == dict(item, tooltip="Deduced type: " + item["label"][2:])
            return predicted

        assert not any(item["position"] in points.values() for item in query())
        ua, ub, uc = (unit(report, text) for report in (a, b, c))
        expect(material([ua]), {"first": "int", "shared": "int"})
        expect(material([ua, ub, ub]), {"first": "int", "second": "double", "shared": "int"})
        expect(material([ub, ua, ub]), {"first": "int", "second": "double", "shared": "int"})
        expect(material([ua, ub, uc, ua]), {"first": "int", "second": "double"})
        # A stale individual unit is omitted, not a reason to discard genuine
        # matching siblings or to treat obsolete observations as current.
        snapshot = material([ua, unit(c, "obsolete bytes")])
        old = expect(snapshot, {"first": "int", "shared": "int"})[0]
        material([ua], binding_text="obsolete binding", error=-32802)
        expect(snapshot, {"first": "int", "shared": "int"})

        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        assert not any(item["position"] in points.values() for item in query())
        resolve(old, error=-32801)
        material([ua], error=-32802)
        fresh, fresh_points = produce(compiler, source, changed, 1, "2.5",
                                      {"first": "int", "shared": "double"}, root / "native-new.json")
        assert fresh_points == points_a
        snapshot = material([unit(fresh, changed), ub], binding_text=changed, version=8)
        expect(snapshot, {"first": "int", "shared": "double"}, version=8)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(queries, "textDocument/inlayHint")
        client.assert_trace(resolves, "inlayHint/resolve")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual aggregate CXC inlay points and JSON-RPC trace PASS")


if __name__ == "__main__":
    main()
