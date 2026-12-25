#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone normalized semantic tokens full/range/delta RPC fixture."""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ int item;\r\nint next;\r\n"


def extent(line, spelling):
    value = SOURCE.splitlines()[line]
    start = value.index(spelling)
    def pos(index):
        return {"line": line, "character": len(value[:index].encode("utf-16-le")) // 2}
    return {"start": pos(start), "end": pos(start + len(spelling))}


def decode(data):
    assert len(data) % 5 == 0, data
    line = character = 0
    rows = []
    for i in range(0, len(data), 5):
        dl, dc, length, kind, modifiers = data[i:i+5]
        line += dl
        character = dc if dl else character + dc
        rows.append((line, character, length, kind, modifiers))
    return rows


def apply_delta(previous, reply):
    if "data" in reply:
        return reply["data"]
    current = list(previous)
    for edit in sorted(reply["edits"], key=lambda row: row["start"], reverse=True):
        start = edit["start"]
        count = edit["deleteCount"]
        assert 0 <= start <= start + count <= len(current), edit
        current[start:start+count] = edit.get("data", [])
    return current


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "tokens.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    a = {"range": extent(0, "item"), "type": 5, "modifiers": 2}
    b = {"range": extent(1, "next"), "type": 5, "modifiers": 4}
    a_start = a["range"]["start"]["character"]
    b_start = b["range"]["start"]["character"]
    expected = [0, a_start, 4, 5, 2, 1, b_start, 4, 5, 4]
    entire = {"start": {"line": 0, "character": 0}, "end": {"line": 2, "character": 0}}
    clipped = {"start": {"line": 0, "character": a_start + 1},
               "end": {"line": 1, "character": b_start + 2}}
    clip_expected = [0, a_start + 1, 3, 5, 2, 1, b_start, 2, 5, 4]
    params = {"textDocument": {"uri": uri}}
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, fulls, ranges, deltas = [], [], [], []
    absent = object()
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {"semanticTokens": {
            "requests": {"full": {"delta": True}, "range": True}, "formats": ["relative"],
            "tokenTypes": ["namespace", "type", "class", "enum", "function", "variable", "parameter",
                           "keyword", "string", "number", "comment", "operator"],
            "tokenModifiers": ["declaration", "definition", "readonly"]}}}}
        initialized = client.request("initialize", init)
        capability = initialized["capabilities"]["semanticTokensProvider"]
        assert capability["full"]["delta"] is True and capability["range"] is True
        assert capability["legend"]["tokenTypes"] == init["capabilities"]["textDocument"]["semanticTokens"]["tokenTypes"]
        assert capability["legend"]["tokenModifiers"] == ["declaration", "definition", "readonly"]
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                          "version": 7, "text": SOURCE}})

        def import_facts(rows, version=7, source_text=SOURCE):
            current = client.request("typeServer/getSnapshot")
            document = {"version": version, "language": "cpp"}
            if source_text is not None:
                document["sourceText"] = source_text
            if rows is not absent:
                document["semantic"] = rows
            request = {"facts": {"format": "cx-editor-facts/1", "provider": "semantic-observation-fixture",
                                 "snapshot": current, "documents": {uri: document}}}
            accepted = client.request("cx/updateFacts", request)
            assert accepted["accepted"] and accepted["snapshot"] > current, accepted
            imports.append((request, accepted))

        def full():
            reply = client.request("textDocument/semanticTokens/full", params)
            fulls.append((params, reply))
            assert isinstance(reply["resultId"], str), reply
            decode(reply["data"])
            return reply

        def ranged(window):
            request = {**params, "range": window}
            reply = client.request("textDocument/semanticTokens/range", request)
            ranges.append((request, reply))
            return reply["data"]

        def delta(previous):
            request = {**params, "previousResultId": previous["resultId"]}
            reply = client.request("textDocument/semanticTokens/full/delta", request)
            deltas.append((request, reply))
            return reply

        def expect_full(expected_data, previous=None):
            result = full()
            assert result["data"] == expected_data and ranged(entire) == expected_data, result
            if previous is not None:
                assert apply_delta(previous["data"], delta(previous)) == expected_data
            return result

        def expect_lexical_fallback(previous):
            result = full()
            records = decode(result["data"])
            # The source contains a real comment and keywords. The current
            # local provider can report those, unlike the explicit two-row
            # observation. Do not use a captured comparison run as an oracle.
            assert (0, 0, 6, 10, 0) in records, records
            assert any(kind == 7 for _, _, _, kind, _ in records), records
            assert result["data"] != expected and ranged(entire) == result["data"], result
            assert apply_delta(previous["data"], delta(previous)) == result["data"]
            return result

        import_facts([a, b])
        bound = expect_full(expected)
        assert ranged(clipped) == clip_expected
        unchanged = delta(bound)
        assert unchanged["edits"] == [] and unchanged["resultId"] == bound["resultId"], unchanged

        import_facts([])
        empty = expect_full([], bound)
        assert ranged(clipped) == []

        # Missing observations do not override current lexical fallback.
        import_facts(absent)
        fallback = expect_lexical_fallback(empty)
        import_facts([a, b], source_text=SOURCE.replace("item", "fake"))
        fallback = expect_lexical_fallback(fallback)
        import_facts([a, b], version=6)
        fallback = expect_lexical_fallback(fallback)

        import_facts([a, b])
        rebound = expect_full(expected, fallback)
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": SOURCE}]})
        fallback = expect_lexical_fallback(rebound)
        import_facts([a, b], version=8)
        expect_full(expected, fallback)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(fulls, "textDocument/semanticTokens/full")
        client.assert_trace(ranges, "textDocument/semanticTokens/range")
        client.assert_trace(deltas, "textDocument/semanticTokens/full/delta")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP exact semantic token ingestion/full/range/delta trace PASS")


if __name__ == "__main__":
    main()
