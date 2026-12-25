#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone workspace symbols and exact provider source ownership."""
import argparse
from copy import deepcopy
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ int run(int value) { return value; }\nint run(double value) { return 1; }\n"


def position(line, text, offset):
    return {"line": line, "character": len(text[:offset].encode("utf-16-le")) // 2}


def extent(line, text, start, end):
    return {"start": position(line, text, start), "end": position(line, text, end)}


def exercise(executable, root, lazy):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "symbols.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    uri = source.as_uri()
    lines = SOURCE.splitlines()
    declarations = []
    expected = {}
    for i, name in enumerate(("run:int", "run:double")):
        start = lines[i].index("int")
        run = lines[i].index("run")
        declaration_range = extent(i, lines[i], start, len(lines[i]))
        declarations.append({"name": "run", "kind": 12,
                             "identity": {"provider": "workspace-symbol-fixture", "id": name},
                             "range": declaration_range,
                             "selectionRange": extent(i, lines[i], run, run + 3)})
        expected[name] = declaration_range

    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries, resolutions = [], [], []
    try:
        symbol_caps = {"resolveSupport": {"properties": ["location.range"]}} if lazy else {}
        initialization = {"rootUri": root.as_uri(), "capabilities": {"workspace": {"symbol": symbol_caps}}}
        initialized = client.request("initialize", initialization)
        assert initialized["capabilities"]["workspaceSymbolProvider"]["resolveProvider"] is True, initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": SOURCE}})

        def import_facts(version, source_text):
            snapshot = client.request("typeServer/getSnapshot")
            document = {"version": version, "language": "cpp", "symbols": declarations}
            if source_text is not None:
                document["sourceText"] = source_text
            facts = {"format": "cx-editor-facts/1", "provider": "workspace-symbol-fixture",
                     "snapshot": snapshot, "documents": {uri: document}}
            params = {"facts": facts}
            accepted = client.request("cx/updateFacts", params)
            assert accepted["accepted"] and accepted["snapshot"] > snapshot, accepted
            imports.append((params, accepted))
            return accepted["snapshot"]

        def query():
            params = {"query": "run"}
            result = client.request("workspace/symbol", params)
            queries.append((params, result))
            return [row for row in result if row.get("name") == "run"]

        def resolve(item, error=None):
            result = client.request("workspaceSymbol/resolve", item, expected_error=error)
            resolutions.append((item, error if error is not None else result))
            return result

        def exact(snapshot, version):
            rows = query()
            typed = [row for row in rows if row.get("data", {}).get("provider") == "cxlsp-workspace-symbol"]
            assert len(typed) == 2, rows
            assert {row["data"]["identity"]["id"] for row in typed} == set(expected), typed
            for item in typed:
                identifier = item["data"]["identity"]["id"]
                assert item["data"]["version"] == version and item["data"]["snapshot"] == snapshot, item
                assert ("range" in item["location"]) == (not lazy), item
                assert item["location"]["uri"] == uri, item
                resolved = resolve(item)
                assert resolved["location"] == {"uri": uri, "range": expected[identifier]}, resolved
                assert resolved["data"] == item["data"], resolved
            return typed[0]

        def ordinary():
            rows = query()
            assert rows, "ordinary workspace symbols disappeared"
            assert all("data" not in row and "range" in row["location"] for row in rows), rows
            return rows

        snapshot = import_facts(7, SOURCE)
        original = exact(snapshot, 7)
        for field, value in (("version", 7.0), ("snapshot", float(snapshot))):
            invalid = deepcopy(original)
            invalid["data"][field] = value
            resolve(invalid, error=-32802)

        # Even at a newly accepted current snapshot, absent/different
        # source text cannot authorize deferred provider identity.
        for source_text in (None, SOURCE.replace("return 1", "return 2")):
            import_facts(7, source_text)
            ordinary()
            resolve(original, error=-32802)
        current = exact(import_facts(7, SOURCE), 7)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        resolve(current, error=-32802)
        ordinary()
        exact(import_facts(8, SOURCE), 8)

        client.assert_trace([(initialization, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(queries, "workspace/symbol")
        client.assert_trace(resolutions, "workspaceSymbol/resolve")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for mode, lazy in (("deferred", True), ("eager", False)):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / mode, lazy)
    print("CXLSP workspaceSymbol exact source binding and protocol trace PASS")


if __name__ == "__main__":
    main()
