#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone actual CXC detail-only local completion validation."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "fixtures" / "cxc_point_inlay.cpp"


def point(text, offset):
    prefix = text[:offset]
    return {"line": prefix.count("\n"), "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def produce(compiler, source, text, typename, evidence):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                             "-std=c++29", str(source)],
                            cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(result.stdout)
    report = json.loads(result.stdout)
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    raw = text.encode("utf-8")
    matches = []
    for i, observation in enumerate(report["observations"]):
        if observation.get("kind") != "declaration" or observation.get("extent") != "byte-range":
            continue
        entity = entities.get(observation.get("entity"), {})
        if entity.get("name") != "value":
            continue
        physical = observation["range"]
        assert (source.parent / Path(physical["file"])).resolve() == source.resolve()
        assert raw[physical["beginByte"]:physical["endByte"]].decode("utf-8") == "value"
        assert physical["beginByte"] == len(text[:text.index("value")].encode("utf-8"))
        declared = types[observation["declared"]]
        assert (declared.get("cppSpelling") or declared["spelling"]) == typename, declared
        matches.append(i)
    assert len(matches) == 1, matches
    return report, matches[0]


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "completion.cpp"
    original = FIXTURE.read_bytes().decode("utf-8")
    changed = original.replace("42;", "42.0;")
    assert changed != original
    report, index = produce(compiler, source, original, "int", root / "native-original.json")
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, completions = [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"completion": {
            "completionItem": {"resolveSupport": {"properties": ["detail", "documentation"]}}}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["completionProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": original}})

        def import_actual(candidate, binding_text, version, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            params = {"snapshot": snapshot, "directory": str(root), "report": candidate,
                      "documents": {uri: {"text": binding_text, "version": version}}}
            reply = client.request("cx/updateCxcFacts", params, expected_error=error)
            imports.append((params, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot

        def query(text, version, typename=None):
            start = text.rindex("value")
            end = start + 3  # val|ue, exact current completion prefix
            params = {"textDocument": {"uri": uri}, "position": point(text, end)}
            reply = client.request("textDocument/completion", params)
            completions.append((params, reply))
            candidates = [item for item in reply["items"] if item["label"] == "value"]
            assert len(candidates) == 1, candidates
            item = candidates[0]
            detail = text[text.index("auto"):text.index(";")+1]
            if typename is not None:
                detail += " (CXC type: " + typename + ")"
            expected = {"label": "value", "kind": 6, "detail": detail,
                        "textEdit": {"range": {"start": point(text, start), "end": point(text, end)},
                                     "newText": "value"},
                        "data": {"provider": "cxlsp-source", "version": version}}
            # The actual candidate remains exactly the local item, including
            # eager detail even when the client can resolve stable items.
            assert item == expected, (item, expected)

        query(original, 7)
        import_actual(report, original, 7)
        query(original, 7, "int")
        import_actual(report, changed, 7, error=-32802)
        query(original, 7, "int")

        # Labelled test-local raw controls, not additional compiler output.
        point_only = deepcopy(report)
        point_only["observations"][index]["extent"] = "point"
        point_only["observations"][index].pop("range")
        import_actual(point_only, original, 7)
        query(original, 7)

        conflict = deepcopy(report)
        altered = deepcopy(conflict["observations"][index])
        # Choose an independently reported different native type ID from
        # this real report; do not manufacture another type table entry.
        declared = altered["declared"]
        altered["declared"] = next(row["id"] for row in report["types"]
                                   if row["id"] != declared and row.get("spelling"))
        conflict["observations"].append(altered)
        import_actual(conflict, original, 7)
        query(original, 7)

        import_actual(report, original, 7)
        query(original, 7, "int")
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        query(changed, 8)
        import_actual(report, original, 7, error=-32802)
        new_report, _ = produce(compiler, source, changed, "double", root / "native-edited.json")
        import_actual(new_report, changed, 8)
        query(changed, 8, "double")

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(completions, "textDocument/completion")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual native completion detail only and protocol trace PASS")


if __name__ == "__main__":
    main()
