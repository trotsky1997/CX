#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone CallHierarchy projected-item conflicts and RPC evidence."""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ int root() { return leaf() + other(); }\r\nint leaf() { return 1; }\r\nint other() { return 2; }\r\n"


def extent(line, start, end):
    value = SOURCE.splitlines()[line]
    def point(index):
        return {"line": line, "character": len(value[:index].encode("utf-16-le")) // 2}
    return {"start": point(start), "end": point(end)}


def token(line, spelling):
    start = SOURCE.splitlines()[line].index(spelling)
    return extent(line, start, start + len(spelling))


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "calls.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    symbols = {}
    for line, name in enumerate(("root", "leaf", "other")):
        value = SOURCE.splitlines()[line]
        symbols[name] = {"name": name, "kind": 12, "symbolId": name,
                         "range": extent(line, value.index("int"), len(value)),
                         "selectionRange": token(line, name)}
    root_row, leaf, other = (symbols[name] for name in ("root", "leaf", "other"))
    sites = {name: token(0, name) for name in ("leaf", "other")}
    calls = [{"callerId": "root", "calleeId": name, "range": site} for name, site in sites.items()]

    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, prepares, outgoing, incoming = [], [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"callHierarchy": {}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["callHierarchyProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                          "version": 7, "text": SOURCE}})

        def import_facts(rows, version=7):
            current = client.request("typeServer/getSnapshot")
            params = {"facts": {"format": "cx-editor-facts/1", "provider": "calls-conflicting-items-fixture",
                                "snapshot": current, "documents": {uri: {"version": version, "sourceText": SOURCE,
                                    "language": "cpp", "symbols": rows, "calls": calls}}}}
            accepted = client.request("cx/updateFacts", params)
            assert accepted["accepted"] and accepted["snapshot"] > current, accepted
            imports.append((params, accepted))
            return accepted["snapshot"]

        def expect_item(item, name, snapshot, version):
            observed = symbols[name]
            assert item == {"name": name, "kind": 12, "uri": uri, "range": observed["range"],
                            "selectionRange": observed["selectionRange"], "data": {
                                "kind": "cx.callHierarchy/1", "snapshot": snapshot, "symbolId": name,
                                "uri": uri, "version": version}}, item

        def prepare(name, snapshot, version=7, present=True):
            params = {"textDocument": {"uri": uri}, "position": symbols[name]["selectionRange"]["start"]}
            result = client.request("textDocument/prepareCallHierarchy", params)
            prepares.append((params, result))
            assert len(result) == int(present), result
            if present:
                expect_item(result[0], name, snapshot, version)
                return result[0]

        def expand(item, is_outgoing):
            method, trace = ("callHierarchy/outgoingCalls", outgoing) if is_outgoing else ("callHierarchy/incomingCalls", incoming)
            params = {"item": item}
            result = client.request(method, params)
            trace.append((params, result))
            return result

        def expect_out(item, names, snapshot, version=7):
            result = expand(item, True)
            assert [edge["to"]["name"] for edge in result] == names, result
            for edge in result:
                name = edge["to"]["name"]
                expect_item(edge["to"], name, snapshot, version)
                assert edge["fromRanges"] == [sites[name]], edge

        def expect_in(item, name, snapshot, version=7):
            result = expand(item, False)
            assert len(result) == 1, result
            expect_item(result[0]["from"], "root", snapshot, version)
            assert result[0]["fromRanges"] == [sites[name]], result

        snapshot = import_facts([root_row, leaf, leaf, other])
        original = prepare("leaf", snapshot)
        expect_out(prepare("root", snapshot), ["leaf", "other"], snapshot)
        expect_in(original, "leaf", snapshot)

        for changes in ({"name": "alternate"}, {"kind": 6}, {"detail": "alternate"}, {"deprecated": True}):
            snapshot = import_facts([root_row, leaf, dict(leaf, **changes), other])
            prepare("leaf", snapshot, present=False)
            expect_out(prepare("root", snapshot), ["other"], snapshot)
            expect_in(prepare("other", snapshot), "other", snapshot)
            assert expand(original, False) == [], "obsolete item cannot expand"

        # A stale explicit duplicate is not evidence of a conflict.
        snapshot = import_facts([root_row, leaf, dict(leaf, name="alternate", version=6), other])
        current = prepare("leaf", snapshot)
        expect_in(current, "leaf", snapshot)
        expect_out(prepare("root", snapshot), ["leaf", "other"], snapshot)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        assert expand(current, False) == [], "edited document invalidates prior item"
        prepare("leaf", snapshot, version=8, present=False)
        snapshot = import_facts([root_row, leaf, other], 8)
        expect_in(prepare("leaf", snapshot, 8), "leaf", snapshot, 8)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(prepares, "textDocument/prepareCallHierarchy")
        client.assert_trace(outgoing, "callHierarchy/outgoingCalls")
        client.assert_trace(incoming, "callHierarchy/incomingCalls")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP CallHierarchy exact projected items and protocol trace PASS")


if __name__ == "__main__":
    main()
