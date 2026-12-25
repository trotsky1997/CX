#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CXC report-local declaration-only navigation fixture."""
import argparse
from copy import deepcopy
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_report_local_highlight_cli import FIXTURE, producer, extent, point


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "local-declaration.cpp"
    original = FIXTURE.read_bytes().decode("utf-8")
    changed = original.replace("value", "renamed")
    report, expected, normalized_rows = producer(compiler, source, original, "value", root / "native-original.json")
    # Preserve producer-observed declaration vs expression distinction in
    # the labelled normalized negative-control inputs below.
    for row in normalized_rows:
        row["cx"]["observationKind"] = next(kind for kind, location in expected.items()
                                             if row["range"] == location)
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, controls, declarations = [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"declaration": {"linkSupport": False}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["declarationProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": original}})

        def import_native(actual_report, text, version, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root), "report": actual_report,
                       "documents": {uri: {"text": text, "version": version}}}
            result = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else result))
            if error is None:
                assert result["accepted"] and result["snapshot"] > snapshot, result

        def normalize_control(rows, symbols=()):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"facts": {"format": "cx-editor-facts/1", "provider": "cxc",
                                 "snapshot": snapshot, "documents": {uri: {"version": 7, "sourceText": original,
                                     "language": "cpp", "types": rows, "symbols": list(symbols)}}}}
            accepted = client.request("cx/updateFacts", request)
            controls.append((request, accepted))
            assert accepted["accepted"] and accepted["snapshot"] > snapshot, accepted

        def declaration(position):
            request = {"textDocument": {"uri": uri}, "position": position}
            result = client.request("textDocument/declaration", request)
            declarations.append((request, result))
            return result

        def location(observations):
            return [{"uri": uri, "range": observations["declaration"]}]

        def expect_native(observations):
            for value in observations.values():
                assert declaration(value["start"]) == location(observations)

        import_native(report, original, 7)
        expect_native(expected)
        import_native(report, changed, 7, error=-32802)
        expect_native(expected)

        # These negative controls are explicitly normalized counterparts,
        # not modified compiler output presented as native observations.
        no_decl = deepcopy(normalized_rows)
        for row in no_decl:
            row["cx"]["observationKind"] = "expression"
        normalize_control(no_decl)
        assert declaration(expected["expression"]["start"]) == []

        foreign = deepcopy(normalized_rows)
        for row in foreign:
            if row["cx"]["observationKind"] == "declaration":
                row["cx"]["entity"]["reportUnit"] = "different-unit-control"
        normalize_control(foreign)
        assert declaration(expected["expression"]["start"]) == []

        ambiguous = deepcopy(normalized_rows)
        duplicate = deepcopy(next(row for row in ambiguous if row["cx"]["observationKind"] == "declaration"))
        duplicate["cx"]["entity"]["reportEntityId"] += 10000
        ambiguous.append(duplicate)
        normalize_control(ambiguous)
        assert declaration(expected["expression"]["start"]) == []
        assert declaration(expected["declaration"]["start"]) == []

        # Stable symbol coverage must suppress the native report-local
        # empty-result guard. The unchanged ordinary lexical declaration
        # path then resolves the written source. No new stable declaration
        # field or global CXC identity is invented by this control.
        other_range = extent(original, original.index("ordinary"), "ordinary")
        stable = {"name": "ordinary", "range": other_range,
                  "identity": {"provider": "explicit-stable-coverage-control", "id": "ordinary"}}
        normalize_control(no_decl, [stable])
        assert declaration(expected["expression"]["start"]) == location(expected)

        import_native(report, original, 7)
        expect_native(expected)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        renamed = {"declaration": extent(changed, changed.index("renamed"), "renamed"),
                   "expression": extent(changed, changed.rindex("renamed"), "renamed")}
        # No current native report is available now; preserve the ordinary
        # lexical navigation behavior on the newly written source.
        assert declaration(renamed["expression"]["start"]) == location(renamed)
        import_native(report, original, 7, error=-32802)
        new_report, new_expected, _ = producer(compiler, source, changed, "renamed", root / "native-edited.json")
        assert new_expected == renamed
        import_native(new_report, changed, 8)
        expect_native(new_expected)
        assert declaration(point(changed, changed.index("42"))) == []

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(controls, "cx/updateFacts")
        client.assert_trace(declarations, "textDocument/declaration")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual CXC report-local declaration-only protocol trace PASS")


if __name__ == "__main__":
    main()
