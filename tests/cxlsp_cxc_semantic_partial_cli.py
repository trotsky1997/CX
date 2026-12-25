#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone actual CXC partial identifier colors and RPC evidence."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "fixtures" / "cxc_point_inlay.cpp"


def point(text, character_offset):
    before = text[:character_offset]
    return {"line": before.count("\n"), "character": len(before.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def decode(data):
    line = char = 0
    assert len(data) % 5 == 0, data
    rows = []
    for i in range(0, len(data), 5):
        dl, dc, length, kind, modifiers = data[i:i+5]
        line += dl
        char = dc if dl else char + dc
        rows.append((line, char, length, kind, modifiers))
    return rows


def producer(compiler, source, text, name, evidence):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                             "-std=c++29", str(source)], cwd=source.parent,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(result.stdout)
    report = json.loads(result.stdout)
    assert report["format"] == "cxc.editor-facts.v1", report
    entities = {row["id"]: row for row in report["entities"]}
    actual = set()
    encoded = text.encode("utf-8")
    for item in report["observations"]:
        if item.get("extent") != "byte-range" or item.get("entity") not in entities:
            continue
        entity = entities[item["entity"]]
        if entity["name"] not in (name, "ordinary", "use"):
            continue
        assert entity.get("isVariable") == (entity["name"] != "use")
        assert entity.get("isFunction") == (entity["name"] == "use")
        raw = item["range"]
        assert (source.parent / Path(raw["file"])).resolve() == source.resolve()
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        spelling = encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8")
        assert spelling == entity["name"], item
        at = point(text, len(prefix))
        actual.add((at["line"], at["character"], len(spelling),
                    4 if entity["isFunction"] else 5, 1 if item["kind"] == "declaration" else 0))
    expected = set()
    for spelling, index, kind, mods in ((name, text.index(name), 5, 1),
                                       ("ordinary", text.index("ordinary"), 5, 1),
                                       ("use", text.index("use"), 4, 1),
                                       (name, text.rindex(name), 5, 0),
                                       ("ordinary", text.rindex("ordinary"), 5, 0)):
        at = point(text, index)
        expected.add((at["line"], at["character"], len(spelling), kind, mods))
    assert len(expected) == 5 and actual == expected, (actual, expected)
    return report, expected


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "semantic.cpp"
    original = FIXTURE.read_bytes().decode("utf-8")
    changed = original.replace("value", "renamed")
    report, expected = producer(compiler, source, original, "value", root / "native-original.json")
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    native_imports, normalized_imports, fulls, ranges = [], [], [], []
    params = {"textDocument": {"uri": uri}}
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        legend = initialized["capabilities"]["semanticTokensProvider"]["legend"]
        assert legend["tokenTypes"][4:6] == ["function", "variable"] and legend["tokenModifiers"][0] == "declaration"
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": original}})

        def import_native(actual_report, text, version, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root), "report": actual_report,
                       "documents": {uri: {"text": text, "version": version}}}
            result = client.request("cx/updateCxcFacts", request, expected_error=error)
            native_imports.append((request, error if error is not None else result))
            if error is None:
                assert result["accepted"] and result["snapshot"] > snapshot

        def import_normalized(rows):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"facts": {"format": "cx-editor-facts/1", "provider": "partial-color-negative-control",
                                 "snapshot": snapshot, "documents": {uri: {"version": 7, "sourceText": original,
                                     "language": "cpp", "semanticCoverage": "partial", "semantic": rows}}}}
            result = client.request("cx/updateFacts", request)
            normalized_imports.append((request, result))
            assert result["accepted"] and result["snapshot"] > snapshot

        def full():
            result = client.request("textDocument/semanticTokens/full", params)
            fulls.append((params, result))
            return result["data"]

        def ranged(text, start, end):
            request = {**params, "range": {"start": point(text, start), "end": point(text, end)}}
            result = client.request("textDocument/semanticTokens/range", request)
            ranges.append((request, result))
            return result["data"]

        def require_lexical(data):
            rows = decode(data)
            assert (0, 0, 6, 10, 0) in rows, rows
            assert (0, 7, 4, 7, 0) in rows, rows   # actual written auto keyword
            return rows

        def require_native(text, name, expected_rows):
            data = full()
            rows = require_lexical(data)
            for row in expected_rows:
                assert rows.count(row) == 1, (row, rows)
            assert ranged(text, 0, len(text)) == data
            start = text.index(name)
            at = point(text, start)
            assert ranged(text, start, start + len(name)) == [at["line"], at["character"], len(name), 5, 1]
            return data

        import_native(report, original, 7)
        require_native(original, "value", expected)
        import_native(report, changed, 7, error=-32802)
        require_native(original, "value", expected)

        # Explicit synthetic normalized negative control, separate from the
        # actual CXC report: conflicting colors at one exact lexical span
        # cannot select one arbitrarily. A single override is observable.
        start = original.index("value")
        extent = {"start": point(original, start), "end": point(original, start + len("value"))}
        a = {"range": extent, "type": 4, "modifiers": 2}
        b = {"range": extent, "type": 1, "modifiers": 4}
        import_normalized([a])
        require_lexical(full())
        assert ranged(original, start, start + 5) == [0, 12, 5, 4, 2]
        import_normalized([a, b])
        require_lexical(full())
        # The authored auto variable is also independently lexically known.
        assert ranged(original, start, start + 5) == [0, 12, 5, 5, 1]

        import_native(report, original, 7)
        require_native(original, "value", expected)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        data = full()
        require_lexical(data)
        assert ranged(changed, 0, len(changed)) == data
        assert not any(row[:3] == (0, 12, 5) for row in decode(data)), "old five-unit observation survived"
        import_native(report, original, 7, error=-32802)
        new_report, new_expected = producer(compiler, source, changed, "renamed", root / "native-edited.json")
        import_native(new_report, changed, 8)
        require_native(changed, "renamed", new_expected)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(native_imports, "cx/updateCxcFacts")
        client.assert_trace(normalized_imports, "cx/updateFacts")
        client.assert_trace(fulls, "textDocument/semanticTokens/full")
        client.assert_trace(ranges, "textDocument/semanticTokens/range")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual CXC partial semantic colors/full/range trace PASS")


if __name__ == "__main__":
    main()
