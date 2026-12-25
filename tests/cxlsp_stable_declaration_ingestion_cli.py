#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone normalized explicit stable declaration RPC fixture."""
import argparse
from copy import deepcopy
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "int use;\n"
TARGET = "/*😀*/ int decl; int def;\r\n"


def extent(text, name):
    start = text.index(name)
    def point(index):
        prefix = text[:index]
        return {"line": prefix.count("\n"),
                "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}
    return {"start": point(start), "end": point(start + len(name))}


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "uses.cpp"
    target = root / "decls.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    target.write_bytes(TARGET.encode("utf-8"))
    uri, target_uri = source.as_uri(), target.as_uri()
    selected = extent(SOURCE, "use")
    declaration = {"uri": target_uri, "range": extent(TARGET, "decl")}
    definition = {"uri": target_uri, "range": extent(TARGET, "def")}
    bound = dict(declaration, version=4, sourceText=TARGET)
    symbol = {"name": "use", "range": selected, "selectionRange": selected, "kind": 13,
              "identity": {"provider": "fixture-stable", "id": "one"},
              "definition": definition, "declaration": [bound, bound]}
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, declarations, definitions = [], [], []
    params = {"textDocument": {"uri": uri}, "position": selected["start"]}
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {
            "declaration": {"linkSupport": False}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["declarationProvider"], initialized
        client.send("initialized", {})
        for document_uri, text, version in ((uri, SOURCE, 7), (target_uri, TARGET, 4)):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": document_uri, "languageId": "cpp", "version": version, "text": text}})

        def import_rows(rows):
            current = client.request("typeServer/getSnapshot")
            request = {"facts": {"format": "cx-editor-facts/1", "provider": "fixture-stable",
                                 "snapshot": current, "documents": {uri: {"version": 7, "sourceText": SOURCE,
                                     "language": "cpp", "symbols": rows}}}}
            reply = client.request("cx/updateFacts", request)
            imports.append((request, reply))
            assert reply["accepted"] and reply["snapshot"] > current, reply

        def query(field, expected):
            reply = client.request("textDocument/" + field, params)
            (declarations if field == "declaration" else definitions).append((params, reply))
            assert reply == expected, (field, reply, expected)

        import_rows([symbol])
        query("declaration", [declaration])  # duplicate location collapses
        query("definition", [definition])    # independent explicit target

        for invalid in (dict(bound, version=3), dict(bound, sourceText=TARGET.replace("decl", "fake")),
                        dict(bound, range={"start": {"line": 0, "character": 3},
                                           "end": {"line": 0, "character": 4}})):
            import_rows([dict(symbol, declaration=invalid)])
            query("declaration", [])  # do not guess the local written declaration
        other = deepcopy(symbol)
        other["identity"]["id"] = "different"
        import_rows([symbol, other])
        query("declaration", [])

        import_rows([symbol])
        query("declaration", [declaration])
        client.send("textDocument/didChange", {"textDocument": {"uri": target_uri, "version": 5},
                    "contentChanges": [{"text": TARGET}]})
        import_rows([symbol])  # current source snapshot but observed target is stale
        query("declaration", [])
        fresh = dict(symbol, declaration=dict(bound, version=5))
        import_rows([fresh])
        query("declaration", [declaration])

        client.send("textDocument/didClose", {"textDocument": {"uri": target_uri}})
        import_rows([fresh])
        query("declaration", [])
        # An explicitly supplied unversioned legacy location is preserved,
        # not guessed from the stable identifier or the definition target.
        import_rows([dict(symbol, declaration=declaration)])
        query("declaration", [declaration])
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": target_uri, "languageId": "cpp", "version": 5, "text": TARGET}})
        import_rows([fresh])
        query("declaration", [declaration])
        query("definition", [definition])

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(declarations, "textDocument/declaration")
        client.assert_trace(definitions, "textDocument/definition")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP explicit stable declaration/definition separation and binding trace PASS")


if __name__ == "__main__":
    main()
