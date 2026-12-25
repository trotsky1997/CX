#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone type hierarchy ambiguity and genuine JSON-RPC trace."""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ struct Base {};\r\nstruct Other {};\r\nstruct Derived : Base, Other {};\r\n"


def span(line, token):
    value = SOURCE.splitlines()[line]
    start = value.index(token)
    def point(index):
        return {"line": line, "character": len(value[:index].encode("utf-16-le")) // 2}
    return {"start": point(start), "end": point(start + len(token))}


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "types.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    base = {"identity": "base", "name": "Base", "kind": 5, "range": span(0, "Base")}
    other = {"identity": "other", "name": "Other", "kind": 5, "range": span(1, "Other")}
    derived = {"identity": "derived", "name": "Derived", "kind": 5,
               "range": span(2, "Derived"), "supertypes": ["base", "other"]}
    records = {row["name"]: row for row in (base, other, derived)}
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, prepares, supers, subs = [], [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"typeHierarchy": {}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["typeHierarchyProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                          "version": 7, "text": SOURCE}})

        def import_facts(rows, version=7):
            current = client.request("typeServer/getSnapshot")
            params = {"facts": {"format": "cx-editor-facts/1", "provider": "hierarchy-ambiguity-fixture",
                                "snapshot": current, "documents": {uri: {"version": version,
                                    "sourceText": SOURCE, "language": "cpp", "types": rows}}}}
            result = client.request("cx/updateFacts", params)
            assert result["accepted"] and result["snapshot"] > current, result
            imports.append((params, result))
            return result["snapshot"]

        def expect_items(result, names, snapshot):
            assert [row["name"] for row in result] == names, result
            for row in result:
                expected = records[row["name"]]
                assert row["uri"] == uri and row["range"] == expected["range"], row
                assert row["selectionRange"] == expected["range"], row
                assert row["data"] == {"snapshot": snapshot,
                                       "identity": 'identity:"' + expected["identity"] + '"',
                                       "uri": uri}, row

        def prepare(name, expected_names, snapshot):
            params = {"textDocument": {"uri": uri}, "position": records[name]["range"]["start"]}
            result = client.request("textDocument/prepareTypeHierarchy", params)
            prepares.append((params, result))
            expect_items(result, expected_names, snapshot)
            return result[0] if result else None

        def related(item, parents, names, snapshot, error=None):
            method, trace = ("typeHierarchy/supertypes", supers) if parents else ("typeHierarchy/subtypes", subs)
            params = {"item": item}
            result = client.request(method, params, expected_error=error)
            trace.append((params, error if error is not None else result))
            if error is None:
                expect_items(result, names, snapshot)
            return result

        # Equal producer duplicates must collapse and remain expandable.
        snapshot = import_facts([base, base, other, derived, derived])
        initial = prepare("Derived", ["Derived"], snapshot)
        parents = related(initial, True, ["Base", "Other"], snapshot)
        related(parents[0], False, ["Derived"], snapshot)

        # Same-identity conflicting target is excluded, but an independent
        # supertype remains usable and may be expanded again.
        snapshot = import_facts([base, dict(base, detail="conflicting observation"), other, derived])
        item = prepare("Derived", ["Derived"], snapshot)
        parents = related(item, True, ["Other"], snapshot)
        related(parents[0], False, ["Derived"], snapshot)
        related(initial, True, [], snapshot, error=-32802)

        snapshot = import_facts([base, other, derived, dict(derived, supertypes=["other"])])
        item = prepare("Other", ["Other"], snapshot)
        related(item, False, [], snapshot)
        item = prepare("Base", ["Base"], snapshot)
        related(item, False, [], snapshot)

        # Explicit stale observation is omitted before ambiguity computation.
        snapshot = import_facts([base, dict(base, detail="stale observation", version=6), other, derived])
        item = prepare("Derived", ["Derived"], snapshot)
        related(item, True, ["Base", "Other"], snapshot)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        related(item, True, [], snapshot, error=-32802)
        prepare("Derived", [], snapshot)
        snapshot = import_facts([base, other, derived], 8)
        related(prepare("Derived", ["Derived"], snapshot), True, ["Base", "Other"], snapshot)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(prepares, "textDocument/prepareTypeHierarchy")
        client.assert_trace(supers, "typeHierarchy/supertypes")
        client.assert_trace(subs, "typeHierarchy/subtypes")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP type hierarchy related ambiguity and protocol trace PASS")


if __name__ == "__main__":
    main()
