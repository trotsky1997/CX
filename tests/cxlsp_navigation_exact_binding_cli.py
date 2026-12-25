#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Standalone navigation over explicitly normalized provider relations.

Source-ready until CXLSP contains exact implementation/typeDefinition
version binding and LocationLink negotiation. The input is a provider fixture, not compiler emission.
"""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "T run() { /*😀*/ return f(value); }\n"
TARGET = "T f(T value) { return value; }\nstruct T {};\n"


def point(line, text, offset):
    return {"line": line, "character": len(text[:offset].encode("utf-16-le")) // 2}


def span(line, text, offset, length):
    return {"start": point(line, text, offset),
            "end": point(line, text, offset + length)}


def identity(kind, identifier):
    return {"provider": "navigation-fixture", "kind": kind, "id": identifier}


def exercise(executable, root, implementation_links, type_links):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "a.cpp"
    target = root / "b.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    target.write_text(TARGET, encoding="utf-8")
    a, b = source.as_uri(), target.as_uri()
    impl_source = span(0, SOURCE, SOURCE.index("f("), 1)
    type_source = span(0, SOURCE, SOURCE.index("value"), len("value"))
    impl_target = span(0, TARGET.splitlines()[0], 0, len(TARGET.splitlines()[0]))
    type_target = span(1, TARGET.splitlines()[1], 0, len(TARGET.splitlines()[1]))
    impl_selection = span(0, TARGET.splitlines()[0], 2, 1)
    type_selection = span(1, TARGET.splitlines()[1], 7, 1)
    f = identity("entity", "f(T)")
    value = identity("entity", "value")
    definition = identity("declaration", "f(T)-definition")
    typ = identity("type", "T")
    other = identity("declaration", "other")
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    traces = {"textDocument/implementation": [], "textDocument/typeDefinition": []}
    imports = []
    try:
        document_capabilities = {}
        if implementation_links is not None:
            document_capabilities["implementation"] = {"linkSupport": implementation_links}
        if type_links is not None:
            document_capabilities["typeDefinition"] = {"linkSupport": type_links}
        initialize_params = {"rootUri": root.as_uri(),
                             "capabilities": {"textDocument": document_capabilities}}
        initialized = client.request("initialize", initialize_params)
        assert initialized["capabilities"]["implementationProvider"] is True, initialized
        assert initialized["capabilities"]["typeDefinitionProvider"] is True, initialized
        client.send("initialized", {})
        for uri, version, body in ((a, 3, SOURCE), (b, 7, TARGET)):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "version": version, "languageId": "cpp", "text": body}})

        def import_facts(source_version, target_version, target_text=TARGET, link_scope="valid"):
            snapshot = client.request("typeServer/getSnapshot")
            nav = {"snapshot": snapshot,
                   "documents": {a: {"version": source_version, "sourceText": SOURCE},
                                 b: {"version": target_version, "sourceText": target_text}},
                   "occurrences": [
                       {"uri": a, "range": impl_source, "identity": f},
                       {"uri": a, "range": type_source, "identity": value}],
                   "targets": [
                       {"uri": b, "range": impl_target, "selectionRange": impl_selection,
                        "identity": definition},
                       {"uri": b, "range": type_target, "selectionRange": type_selection,
                        "identity": typ}],
                   "relations": [
                       {"source": f, "method": "implementation", "targets": [definition], "complete": True},
                       {"source": value, "method": "typeDefinition", "targets": [typ], "complete": True}]}
            if link_scope == "missing":
                del nav["targets"][0]["selectionRange"]
            elif link_scope == "outside":
                nav["targets"][0]["selectionRange"] = type_selection
            elif link_scope == "conflict":
                nav["targets"].append({**nav["targets"][0],
                                       "selectionRange": span(0, TARGET.splitlines()[0], 0, 1)})
            elif link_scope == "duplicate":
                nav["targets"].append(dict(nav["targets"][0]))
            elif link_scope == "mixed":
                nav["targets"].append({"uri": b, "range": type_target, "identity": other})
                nav["relations"][0]["targets"].append(other)
            else:
                assert link_scope == "valid"
            facts = {"format": "cx-editor-facts/1", "provider": "navigation-fixture",
                     "snapshot": snapshot, "documents": {}, "implementationNavigation": nav}
            params = {"facts": facts}
            accepted = client.request("cx/updateFacts", params)
            assert accepted["accepted"] is True and accepted["snapshot"] > snapshot, accepted
            imports.append((params, accepted))

        def query_pair(version=None, error=None, link_scope="valid"):
            for method, origin, destination, selection, supported in (
                ("textDocument/implementation", impl_source, impl_target,
                 impl_selection, implementation_links),
                ("textDocument/typeDefinition", type_source, type_target,
                 type_selection, type_links),
            ):
                doc = {"uri": a}
                if version is not None:
                    doc["version"] = version
                params = {"textDocument": doc, "position": origin["start"]}
                reply = client.request(method, params, expected_error=error)
                use_links = supported is True and (method == "textDocument/typeDefinition" or
                                                      link_scope in ("valid", "duplicate"))
                if use_links:
                    expected = [{"targetUri": b, "targetRange": destination,
                                 "targetSelectionRange": selection}]
                else:
                    expected = [{"uri": b, "range": destination}]
                    if method == "textDocument/implementation" and link_scope == "mixed":
                        expected.append({"uri": b, "range": type_target})
                if error is None:
                    assert reply == expected, reply
                traces[method].append((params, error if error is not None else expected))

        # Positive exact binding (including standard omitted request version).
        import_facts(3, 7)
        query_pair()
        query_pair(version=3)
        query_pair(version=3.0, error=-32802)
        # Same-valued floating provider versions are not current integers.
        import_facts(3.0, 7)
        query_pair(error=-32803)
        import_facts(3, 7.0)
        query_pair(error=-32803)
        # Real didChange invalidates the old report, then even a newly bound
        # snapshot cannot relabel old target text as the current version.
        import_facts(3, 7)
        changed = TARGET.replace("return value", "return T{}  ")
        client.send("textDocument/didChange", {"textDocument": {"uri": b, "version": 8},
                    "contentChanges": [{"text": changed}]})
        query_pair(error=-32803)
        import_facts(3, 8, target_text=TARGET)
        query_pair(error=-32803)
        # Recover using the actual changed buffer, whose selected locations
        # remain unchanged.
        import_facts(3, 8, target_text=changed)
        query_pair()
        # Same actual current buffers and relations, with independently
        # varied explicit target selection evidence.
        for scope in ("missing", "outside", "conflict", "mixed", "duplicate"):
            import_facts(3, 8, target_text=changed, link_scope=scope)
            query_pair(link_scope=scope)
        client.assert_trace([(initialize_params, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        for method, expected in traces.items():
            client.assert_trace(expected, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for mode, impl, typ in (("legacy", None, None), ("implementation-links", True, False),
                            ("type-links", False, True), ("both-links", True, True),
                            ("invalid-links", "true", 1)):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / mode, impl, typ)
    print("CXLSP implementation/typeDefinition exact binding, LocationLink and protocol trace PASS")


if __name__ == "__main__":
    main()
