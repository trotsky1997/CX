#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CXC dedicated auto inlay observations through CXLSP."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "fixtures" / "cxc_point_inlay.cpp"


def producer(compiler, source, text, expected_type, evidence):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                                "-std=c++29", str(source)],
                               cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               check=True)
    evidence.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1" and report["columnUnit"] == "byte"
    rows = report["inlayObservations"]
    assert len(rows) == 1, rows
    row = rows[0]
    assert row["extent"] == "point" and row["kind"] == "auto" and row["name"] == "value"
    assert row["type"] == expected_type, row
    prefix = text.splitlines()[0].split("value", 1)[0]
    assert row["line"] == 1 and row["column"] == len(prefix.encode("utf-8")) + 1, row
    observed_file = Path(row["file"])
    assert (source.parent / observed_file).resolve() == source.resolve(), row
    point = {"line": 0, "character": len(prefix.encode("utf-16-le")) // 2}
    assert point == {"line": 0, "character": 12}, point
    return report, point


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "point-inlay.cpp"
    original = FIXTURE.read_bytes().decode("utf-8")
    # Preserve the producer fixture text, including its actual astral character.
    changed = original.replace("42;", "42.0;")
    assert changed != original
    report, point = producer(compiler, source, original, "int", root / "native-original.json")
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries, resolves = [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"inlayHint": {
            "resolveSupport": {"properties": ["tooltip"]}}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["inlayHintProvider"]["resolveProvider"] is True
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": original}})

        def import_actual(actual_report, binding_text, version, error=None):
            current = client.request("typeServer/getSnapshot")
            params = {"snapshot": current, "directory": str(root), "report": actual_report,
                      "documents": {uri: {"text": binding_text, "version": version}}}
            result = client.request("cx/updateCxcFacts", params, expected_error=error)
            imports.append((params, error if error is not None else result))
            if error is None:
                assert result["accepted"] and result["snapshot"] > current, result
                return result["snapshot"]

        def query():
            params = {"textDocument": {"uri": uri},
                      "range": {"start": {"line": 0, "character": 0},
                                "end": {"line": 1, "character": 0}}}
            result = client.request("textDocument/inlayHint", params)
            queries.append((params, result))
            return result

        def resolve(item, error=None):
            result = client.request("inlayHint/resolve", item, expected_error=error)
            resolves.append((item, error if error is not None else result))
            return result

        def expect_point(type_name, snapshot, version):
            matches = [item for item in query() if item["position"] == point and item["label"] == ": " + type_name]
            assert len(matches) == 1, matches
            item = matches[0]
            assert item == {"position": point, "label": ": " + type_name, "kind": 1,
                            "data": {"uri": uri, "version": version, "snapshot": snapshot}}, item
            assert resolve(item) == dict(item, tooltip="Deduced type: " + type_name)
            return item

        assert query() == [], "local syntax must not invent auto deduced inlay"
        snapshot = import_actual(report, original, 7)
        previous = expect_point("int", snapshot, 7)

        # Contradictory compiler input binding must fail without replacing
        # the already current native report.
        import_actual(report, changed, 7, error=-32802)
        assert expect_point("int", snapshot, 7) == previous

        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        assert query() == [], "old typed point must be absent after edit"
        resolve(previous, error=-32801)
        import_actual(report, original, 7, error=-32802)

        new_report, new_point = producer(compiler, source, changed, "double", root / "native-edited.json")
        assert new_point == point
        snapshot = import_actual(new_report, changed, 8)
        current = expect_point("double", snapshot, 8)
        assert not any(item["position"] == point and item["label"] == ": int" for item in query())
        client.send("textDocument/didClose", {"textDocument": {"uri": uri}})
        resolve(current, error=-32801)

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
    print("CXLSP actual CXC dedicated inlay points and protocol trace PASS")


if __name__ == "__main__":
    main()
