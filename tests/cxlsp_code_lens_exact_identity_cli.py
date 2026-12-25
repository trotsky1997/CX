#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Source-ready standalone CodeLens same-location provider identity fixture."""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ int f;\r\nint a = f;\r\nint b = f;\r\n"
PROVIDER = "code-lens-identity-fixture"


def extent(line, token):
    value = SOURCE.splitlines()[line]
    start = value.index(token)
    def point(index):
        return {"line": line, "character": len(value[:index].encode("utf-16-le")) // 2}
    return {"start": point(start), "end": point(start + len(token))}


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "lens.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    where = extent(0, "f")
    references = [{"uri": uri, "range": extent(line, "f")} for line in (1, 2)]

    def symbol(identifier, index):
        return {"name": "f", "kind": 13, "range": where, "selectionRange": where,
                "identity": {"provider": PROVIDER, "id": identifier},
                "references": [references[index]]}

    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries, resolutions = [], [], []
    try:
        initialization = {"rootUri": root.as_uri(),
                          "capabilities": {"experimental": {"cx": {"deferCodeLenses": True}}}}
        initialized = client.request("initialize", initialization)
        assert initialized["capabilities"]["codeLensProvider"]["resolveProvider"] is True
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": SOURCE}})

        def import_facts(rows):
            snapshot = client.request("typeServer/getSnapshot")
            params = {"facts": {"format": "cx-editor-facts/1", "provider": PROVIDER,
                                "snapshot": snapshot, "documents": {uri: {"version": 7,
                                    "sourceText": SOURCE, "language": "cpp", "symbols": rows}}}}
            result = client.request("cx/updateFacts", params)
            assert result["accepted"] and result["snapshot"] > snapshot, result
            imports.append((params, result))
            return result["snapshot"]

        def query():
            params = {"textDocument": {"uri": uri}}
            result = client.request("textDocument/codeLens", params)
            queries.append((params, result))
            return result

        def resolve(item, error=None):
            result = client.request("codeLens/resolve", item, expected_error=error)
            resolutions.append((item, error if error is not None else result))
            return result

        def expect_row(item, snapshot, identity):
            assert item["range"] == where and "command" not in item, item
            assert item["data"] == {"provider": PROVIDER, "version": 7, "kind": "references",
                                    "identity": {"provider": PROVIDER, "id": identity},
                                    "uri": uri, "snapshot": snapshot, "range": where}, item

        def expect_resolution(item, index):
            result = resolve(item)
            assert result["range"] == where and result["data"]["identity"] == item["data"]["identity"], result
            assert result["command"] == {"title": "1 references", "command": "cxlsp.showReferences",
                                         "arguments": [uri, where["start"], [references[index]]]}, result

        snapshot = import_facts([symbol("left", 0), symbol("right", 1)])
        first = query()
        assert len(first) == 2, first
        for item, identifier, index in zip(first, ("left", "right"), (0, 1)):
            expect_row(item, snapshot, identifier)
            expect_resolution(item, index)

        # One exact identity can have contradictory recorded reference sets.
        # Neither row may silently select the other one's command.
        snapshot = import_facts([symbol("left", 0), symbol("left", 1), symbol("right", 1)])
        conflicting = query()
        assert len(conflicting) == 3, conflicting
        assert conflicting[0] == conflicting[1], conflicting
        for item in conflicting[:2]:
            expect_row(item, snapshot, "left")
            resolve(item, error=-32602)
        expect_row(conflicting[2], snapshot, "right")
        expect_resolution(conflicting[2], 1)
        resolve(first[0], error=-32802)

        snapshot = import_facts([symbol("left", 0), symbol("left", 0)])
        duplicates = query()
        assert len(duplicates) == 2 and duplicates[0] == duplicates[1], duplicates
        for item in duplicates:
            expect_row(item, snapshot, "left")
            expect_resolution(item, 0)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        resolve(duplicates[0], error=-32802)

        client.assert_trace([(initialization, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(queries, "textDocument/codeLens")
        client.assert_trace(resolutions, "codeLens/resolve")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP CodeLens exact identity and protocol trace PASS")


if __name__ == "__main__":
    main()
