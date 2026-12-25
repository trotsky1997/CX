#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CXC report-local Text highlights, no rename authority."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "fixtures" / "cxc_point_inlay.cpp"


def point(text, offset):
    prefix = text[:offset]
    return {"line": prefix.count("\n"), "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def extent(text, offset, spelling):
    return {"start": point(text, offset), "end": point(text, offset + len(spelling))}


def producer(compiler, source, text, name, evidence):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                             "-std=c++29", str(source)],
                            cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(result.stdout)
    report = json.loads(result.stdout)
    assert report["format"] == "cxc.editor-facts.v1" and report["columnUnit"] == "byte", report
    entities = {row["id"]: row for row in report["entities"]}
    expected = {}
    raw = text.encode("utf-8")
    matches = []
    for observation in report["observations"]:
        if observation.get("extent") != "byte-range" or observation.get("entity") not in entities:
            continue
        entity = entities[observation["entity"]]
        if entity.get("name") != name:
            continue
        physical = observation["range"]
        assert (source.parent / Path(physical["file"])).resolve() == source.resolve(), observation
        prefix = raw[:physical["beginByte"]].decode("utf-8")
        spelling = raw[physical["beginByte"]:physical["endByte"]].decode("utf-8")
        assert spelling == name, observation
        observed_range = extent(text, len(prefix), name)
        assert observation["kind"] in ("declaration", "expression")
        expected[observation["kind"]] = observed_range
        # Derived only from the real observed ranges and entity metadata,
        # for a separately labelled normalized stable-coverage control.
        matches.append({"range": observed_range, "cx": {"provider": "cxc", "origin": "cxc.editor-facts.v1",
                        "rangeMeaning": "compiler-identifier-byte-range", "physicalRange": physical,
                        "entity": {"identityScope": "report", "reportUnit": report["unit"],
                                   "reportEntityId": entity["id"], "name": name}}})
    assert len(matches) == 2, matches
    assert len({row["cx"]["entity"]["reportEntityId"] for row in matches}) == 1, matches
    assert expected == {"declaration": extent(text, text.index(name), name),
                        "expression": extent(text, text.rindex(name), name)}, expected
    return report, expected, matches


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "local-highlight.cpp"
    foreign = root / "unobserved.cpp"
    original = FIXTURE.read_bytes().decode("utf-8")
    changed = original.replace("value", "renamed")
    report, expected, normalized_rows = producer(compiler, source, original, "value", root / "native-original.json")
    foreign.write_bytes(original.encode("utf-8"))
    uri, unrelated_uri = source.as_uri(), foreign.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, controls, highlights, prepares, renames = [], [], [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["documentHighlightProvider"] is True
        client.send("initialized", {})
        for document_uri in (uri, unrelated_uri):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": document_uri, "languageId": "cpp", "version": 7, "text": original}})

        def import_actual(actual_report, text, version, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            params = {"snapshot": snapshot, "directory": str(root), "report": actual_report,
                      "documents": {uri: {"text": text, "version": version}}}
            result = client.request("cx/updateCxcFacts", params, expected_error=error)
            imports.append((params, error if error is not None else result))
            if error is None:
                assert result["accepted"] and result["snapshot"] > snapshot, result

        def highlight(document_uri, position):
            params = {"textDocument": {"uri": document_uri}, "position": position}
            result = client.request("textDocument/documentHighlight", params)
            highlights.append((params, result))
            return result

        def no_rename(position):
            params = {"textDocument": {"uri": uri}, "position": position}
            result = client.request("textDocument/prepareRename", params)
            prepares.append((params, result))
            assert result is None, result
            params = dict(params, newName="notAuthorized")
            result = client.request("textDocument/rename", params)
            renames.append((params, result))
            assert result is None, result

        def expect_current(observations):
            result = [{"range": observations[kind], "kind": 1} for kind in ("declaration", "expression")]
            for observation in observations.values():
                assert highlight(uri, observation["start"]) == result
                no_rename(observation["start"])

        assert highlight(uri, expected["declaration"]["start"]) == []
        import_actual(report, original, 7)
        expect_current(expected)
        assert highlight(unrelated_uri, expected["declaration"]["start"]) == [], "entity leaked across documents"
        import_actual(report, changed, 7, error=-32802)
        expect_current(expected)

        # Explicit normalized stable-symbol control: actual report-local
        # rows are preserved but an independently supplied stable symbol
        # takes precedence. No new producer fact or edit is claimed.
        snapshot = client.request("typeServer/getSnapshot")
        other = extent(original, original.index("ordinary"), "ordinary")
        other_ref = extent(original, original.rindex("ordinary"), "ordinary")
        request = {"facts": {"format": "cx-editor-facts/1", "provider": "cxc",
                             "snapshot": snapshot, "documents": {uri: {"version": 7, "sourceText": original,
                                "types": normalized_rows, "symbols": [{"name": "ordinary", "range": other,
                                    "identity": {"provider": "stable-control", "id": "ordinary"},
                                    "references": [{"uri": uri, "version": 7, "range": other_ref}]}]}}}}
        accepted = client.request("cx/updateFacts", request)
        controls.append((request, accepted))
        assert accepted["accepted"] and accepted["snapshot"] > snapshot, accepted
        assert highlight(uri, expected["declaration"]["start"]) == []
        assert highlight(uri, other["start"]) == [{"range": other, "kind": 1}, {"range": other_ref, "kind": 1}]
        no_rename(expected["declaration"]["start"])

        import_actual(report, original, 7)
        expect_current(expected)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        assert highlight(uri, expected["declaration"]["start"]) == []
        no_rename(expected["declaration"]["start"])
        import_actual(report, original, 7, error=-32802)

        new_report, new_expected, _ = producer(compiler, source, changed, "renamed", root / "native-edited.json")
        import_actual(new_report, changed, 8)
        expect_current(new_expected)
        assert highlight(unrelated_uri, expected["declaration"]["start"]) == []

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(controls, "cx/updateFacts")
        client.assert_trace(highlights, "textDocument/documentHighlight")
        client.assert_trace(prepares, "textDocument/prepareRename")
        client.assert_trace(renames, "textDocument/rename")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual CXC report-local highlights/rename negative trace PASS")


if __name__ == "__main__":
    main()
