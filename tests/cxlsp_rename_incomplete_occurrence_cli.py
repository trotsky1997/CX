#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone normal typed rename versus explicit missing occurrences.

The source is a normalized provider fixture, not compiler production.
"""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ int value;\nint other;"
TARGET = "value"


def pos(line, character):
    return {"line": line, "character": character}


def span(line, start, end):
    return {"start": pos(line, start), "end": pos(line, end)}


def identity(identifier):
    return {"provider": "rename-fixture", "id": identifier}


def exercise(executable, root, scope):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "main.cpp"
    target = root / ("use.cpp2" if scope == "mapped" else "use.cpp")
    generated = root / "use.generated.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    target.write_text(TARGET, encoding="utf-8")
    a, b, g = source.as_uri(), target.as_uri(), generated.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    try:
        init_params = {"rootUri": root.as_uri(), "capabilities": {
            "workspace": {"workspaceEdit": {"documentChanges": True}},
            "textDocument": {"rename": {"prepareSupport": True}}}}
        initialized = client.request("initialize", init_params)
        assert initialized["capabilities"]["renameProvider"], initialized
        client.send("initialized", {})
        for uri, version, text in ((a, 3, SOURCE), (b, 7, TARGET)):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "version": version,
                "languageId": "cpp2" if scope == "mapped" and uri == b else "cpp", "text": text}})
        if scope == "closed":
            client.send("textDocument/didClose", {"textDocument": {"uri": b}})
        ref = {"uri": b, "version": 7, "range": span(0, 0, 5)}
        if scope == "stale":
            ref["version"] = 6
        if scope == "out-of-range":
            ref["range"] = span(0, 0, 6)
        if scope in ("unmapped", "mapped"):
            ref["uri"] = g
            ref["version"] = 99
        value = {"name": "value", "kind": 13, "range": span(0, 7, 17),
                 "selectionRange": span(0, 11, 16), "identity": identity("value"),
                 "references": [ref]}
        other = {"name": "other", "kind": 13, "range": span(1, 0, 10),
                 "selectionRange": span(1, 4, 9), "identity": identity("other")}
        if scope == "duplicate":
            value["references"].append(dict(ref))
        if scope == "other-incomplete":
            other["references"] = [{"uri": (root / "missing.cpp").as_uri(),
                                    "version": 3, "range": span(0, 0, 5)}]
        snapshot = client.request("typeServer/getSnapshot")
        docs = {a: {"version": 3, "sourceText": SOURCE, "language": "cpp",
                    "symbols": [value, other]}}
        if scope == "mapped":
            # Exact mapped source ownership is independently required;
            # the generated version must not be used for original edits.
            docs[b] = {"version": 7, "sourceText": TARGET, "language": "cpp2"}
        facts = {"format": "cx-editor-facts/1", "provider": "rename-fixture",
                 "snapshot": snapshot, "documents": docs}
        if scope in ("unmapped", "mapped"):
            facts["sourceMaps"] = [{"generatedUri": g,
                                    "generatedRange": span(0, 0, 5) if scope == "mapped" else span(0, 10, 15),
                                    "originalUri": b, "originalRange": span(0, 0, 5)}]
        update = {"facts": facts}
        accepted = client.request("cx/updateFacts", update)
        assert accepted["accepted"] and accepted["snapshot"] > snapshot, accepted

        params = {"textDocument": {"uri": a}, "position": pos(0, 11)}
        rename_params = {**params, "newName": "replacement"}
        prepare = client.request("textDocument/prepareRename", params)
        rename = client.request("textDocument/rename", rename_params)
        highlight = client.request("textDocument/documentHighlight", params)
        valid = scope in ("valid", "duplicate", "other-incomplete", "mapped")
        assert highlight == [{"range": span(0, 11, 16), "kind": 1}], highlight
        if valid:
            assert prepare == {"range": span(0, 11, 16), "placeholder": "value"}, prepare
            expected = {"documentChanges": [
                {"textDocument": {"uri": a, "version": 3},
                 "edits": [{"range": span(0, 11, 16), "newText": "replacement"}]},
                {"textDocument": {"uri": b, "version": 7},
                 "edits": [{"range": span(0, 0, 5), "newText": "replacement"}]},
            ]}
            assert rename == expected, rename
        else:
            assert prepare is None and rename is None, (scope, prepare, rename)
            expected = None
        assert source.read_text(encoding="utf-8") == SOURCE and target.read_text(encoding="utf-8") == TARGET
        client.assert_trace([(init_params, initialized)], "initialize")
        client.assert_trace([(update, accepted)], "cx/updateFacts")
        client.assert_trace([(params, prepare)], "textDocument/prepareRename")
        client.assert_trace([(rename_params, expected)], "textDocument/rename")
        client.assert_trace([(params, highlight)], "textDocument/documentHighlight")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for scope in ("valid", "closed", "stale", "out-of-range", "unmapped", "duplicate",
                  "other-incomplete", "mapped"):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / scope, scope)
    print("CXLSP explicit incomplete occurrence rename/highlight protocol trace PASS")


if __name__ == "__main__":
    main()
