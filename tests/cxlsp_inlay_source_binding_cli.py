#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone inlay hint current observation binding and protocol trace."""
import argparse
from copy import deepcopy
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ auto value = 42;\r\nf(value);\r\n"


def position(line, offset):
    value = SOURCE.splitlines()[line]
    return {"line": line, "character": len(value[:offset].encode("utf-16-le")) // 2}


def extent(line, token):
    value = SOURCE.splitlines()[line]
    start = value.index(token)
    return {"start": position(line, start), "end": position(line, start + len(token))}


def exercise(executable, root, lazy):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "hints.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    auto_range = extent(0, "auto")
    argument_range = extent(1, "value")
    labels = [{"position": auto_range["end"], "kind": 1, "label": ": int"},
              {"position": argument_range["start"], "kind": 2, "label": "count:"}]
    tooltips = ("Deduced type: int", "Parameter: count")
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries, resolutions = [], [], []
    try:
        caps = {"resolveSupport": {"properties": ["tooltip"]}} if lazy else {}
        initialization = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"inlayHint": caps}}}
        initialized = client.request("initialize", initialization)
        assert initialized["capabilities"]["inlayHintProvider"]["resolveProvider"] is True, initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": SOURCE}})

        def import_facts(version, source_text):
            snapshot = client.request("typeServer/getSnapshot")
            document = {"version": version, "language": "cpp",
                        "autoTypes": [{"range": auto_range, "type": "int"}],
                        "calls": [{"arguments": [{"range": argument_range, "parameterName": "count"}]}]}
            if source_text is not None:
                document["sourceText"] = source_text
            params = {"facts": {"format": "cx-editor-facts/1", "provider": "inlay-binding-fixture",
                                "snapshot": snapshot, "documents": {uri: document}}}
            accepted = client.request("cx/updateFacts", params)
            assert accepted["accepted"] and accepted["snapshot"] > snapshot, accepted
            imports.append((params, accepted))
            return accepted["snapshot"]

        def query():
            params = {"textDocument": {"uri": uri},
                      "range": {"start": {"line": 0, "character": 0},
                                "end": {"line": 2, "character": 0}}}
            result = client.request("textDocument/inlayHint", params)
            queries.append((params, result))
            return result

        def resolve(item, error=None):
            result = client.request("inlayHint/resolve", item, expected_error=error)
            resolutions.append((item, error if error is not None else result))
            return result

        def expect_exact(snapshot, version):
            rows = query()
            if not lazy:
                assert rows == labels, rows
                return None
            expected = [dict(label, data={"uri": uri, "snapshot": snapshot, "version": version})
                        for label in labels]
            assert rows == expected, rows
            for item, tooltip in zip(rows, tooltips):
                result = resolve(item)
                assert result == dict(item, tooltip=tooltip), result
            return rows

        assert query() == [], "syntax is not typed evidence"
        original = expect_exact(import_facts(7, SOURCE), 7)
        if lazy:
            for field, value in (("version", 7.0), ("snapshot", float(original[0]["data"]["snapshot"]))):
                invalid = deepcopy(original[0])
                invalid["data"][field] = value
                resolve(invalid, error=-32602)

        import_facts(7, None)
        assert query() == labels, "legacy labels must not become deferred observations"
        if lazy:
            for item in original:
                resolve(item, error=-32801)
        import_facts(7, SOURCE.replace("42", "43"))
        assert query() == [], "contradictory source text must not yield typed hints"
        current = expect_exact(import_facts(7, SOURCE), 7)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        assert query() == [], "previous version cannot yield current hints"
        if lazy:
            for item in current:
                resolve(item, error=-32801)
        rebound = expect_exact(import_facts(8, SOURCE), 8)
        client.send("textDocument/didClose", {"textDocument": {"uri": uri}})
        if lazy:
            resolve(rebound[0], error=-32801)

        client.assert_trace([(initialization, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(queries, "textDocument/inlayHint")
        client.assert_trace(resolutions, "inlayHint/resolve")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for mode, lazy in (("deferred", True), ("ordinary", False)):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / mode, lazy)
    print("CXLSP exact inlay observation binding and protocol trace PASS")


if __name__ == "__main__":
    main()
