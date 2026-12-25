#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual standalone document symbols over normalized nested provider rows.

Source-ready until the fresh standalone contains nested provider traversal.
"""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "namespace N {\r\nclass C {\r\n/*😀*/ int m;\r\n};\r\n}\r\n"
METHOD = "textDocument/documentSymbol"


def pos(line, character):
    return {"line": line, "character": character}


def span(sl, sc, el, ec):
    return {"start": pos(sl, sc), "end": pos(el, ec)}


def symbol(identifier, name, kind, extent, selection):
    return {"id": identifier, "name": name, "kind": kind,
            "range": extent, "selectionRange": selection}


def report_rows(mode):
    member = symbol("m", "m", 8, span(2, 0, 2, 13), span(2, 11, 2, 12))
    klass = symbol("c", "C", 5, span(1, 0, 3, 2), span(1, 6, 1, 7))
    namespace = symbol("n", "N", 3, span(0, 0, 4, 1), span(0, 10, 0, 11))
    if mode == "matching":
        member["parentId"] = "c"
    if mode == "conflict":
        member["parentId"] = "n"
    if mode == "null-parent":
        member["parentId"] = None
    if mode == "stale-parent":
        klass["version"] = 6
    if mode == "missing-id":
        del klass["id"]
    if mode == "outside":
        member["range"] = span(0, 0, 2, 13)
    klass["children"] = [member]
    namespace["children"] = [klass]
    rows = [namespace]
    if mode == "duplicate":
        rows.append(member)
    if mode == "flat-child":
        del klass["children"]
        member["parentId"] = "c"
        rows.append(member)
    return rows


def expected_projection(uri, mode, hierarchical):
    count = (1 if mode in ("stale-parent", "missing-id") else
             2 if mode in ("conflict", "null-parent", "outside", "duplicate") else 3)
    items = [
        {"name": "N", "kind": 3, "range": span(0, 0, 4, 1), "selectionRange": span(0, 10, 0, 11)},
        {"name": "C", "kind": 5, "range": span(1, 0, 3, 2), "selectionRange": span(1, 6, 1, 7)},
        {"name": "m", "kind": 8, "range": span(2, 0, 2, 13), "selectionRange": span(2, 11, 2, 12)},
    ][:count]
    if hierarchical:
        for i in range(count - 2, -1, -1):
            items[i]["children"] = [items[i + 1]]
        return [items[0]]
    result = []
    for i, entry in enumerate(items):
        row = {"name": entry["name"], "kind": entry["kind"],
               "location": {"uri": uri, "range": entry["range"]}}
        if i:
            row["containerName"] = items[i - 1]["name"]
        result.append(row)
    return result


def exercise(executable, root, capability):
    root.mkdir(parents=True, exist_ok=True)
    path = root / "symbols.cpp"
    path.write_bytes(SOURCE.encode("utf-8"))
    uri = path.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    requests = []
    imports = []
    try:
        symbol_caps = {} if capability is None else {"hierarchicalDocumentSymbolSupport": capability}
        init_params = {"rootUri": root.as_uri(), "capabilities": {
            "textDocument": {"documentSymbol": symbol_caps}}}
        initialized = client.request("initialize", init_params)
        assert initialized["capabilities"]["documentSymbolProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": SOURCE}})
        for mode in ("nested", "matching", "conflict", "null-parent", "stale-parent",
                     "missing-id", "outside", "duplicate", "flat-child"):
            snapshot = client.request("typeServer/getSnapshot")
            facts = {"format": "cx-editor-facts/1", "provider": "nested-symbol-fixture",
                     "snapshot": snapshot, "documents": {uri: {
                         "version": 7, "sourceText": SOURCE, "language": "cpp",
                         "symbols": report_rows(mode)}}}
            update = {"facts": facts}
            accepted = client.request("cx/updateFacts", update)
            assert accepted["accepted"] is True and accepted["snapshot"] > snapshot, accepted
            imports.append((update, accepted))
            params = {"textDocument": {"uri": uri}}
            result = client.request(METHOD, params)
            expected = expected_projection(uri, mode, capability is True)
            assert result == expected, (mode, result, expected)
            requests.append((params, expected))

        # Real document change invalidates the old provider. A lexical
        # fallback may return new symbols, but must not reproduce old rows.
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": "int unrelated;\n"}]})
        params = {"textDocument": {"uri": uri}}
        result = client.request(METHOD, params)
        pending = list(result or [])
        while pending:
            row = pending.pop()
            assert row["name"] not in ("N", "C", "m"), result
            pending.extend(row.get("children", []))
        requests.append((params, result))
        client.assert_trace([(init_params, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(requests, METHOD)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for mode, support in (("hierarchy", True), ("flat", False), ("default", None),
                          ("nonboolean", "true")):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / mode, support)
    print("CXLSP nested DocumentSymbol normalized report and protocol trace PASS")


if __name__ == "__main__":
    main()
