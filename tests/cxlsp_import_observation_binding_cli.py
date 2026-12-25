#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual standalone normalized import code actions and owned-text edits.

Source-ready until the fresh standalone includes observation binding.
No compiler execution or external file edits are requested.
"""
import argparse
import json
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "int run(){ /*😀*/ List; }\r\n"
METHOD = "textDocument/codeAction"


def utf16_position(text, offset):
    prefix = text[:offset]
    return {"line": prefix.count("\n"),
            "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def symbol_range(text):
    start = text.index("List")
    return {"start": utf16_position(text, start), "end": utf16_position(text, start + 4)}


def offset(text, position):
    lines = text.splitlines(keepends=True)
    assert type(position["line"]) is int and type(position["character"]) is int
    assert 0 <= position["line"] < len(lines), position
    line = lines[position["line"]].rstrip("\r\n")
    target = position["character"]
    assert target >= 0
    for i in range(len(line) + 1):
        if len(line[:i].encode("utf-16-le")) // 2 == target:
            return sum(map(len, lines[:position["line"]])) + i
    raise AssertionError(f"not an exact UTF-16 boundary: {position}")


def apply_owned_text(text, uri, version, edit, versioned):
    if versioned:
        assert set(edit) == {"documentChanges"} and len(edit["documentChanges"]) == 1, edit
        change = edit["documentChanges"][0]
        assert change["textDocument"] == {"uri": uri, "version": version}, change
        edits = change["edits"]
    else:
        assert set(edit) == {"changes"} and set(edit["changes"]) == {uri}, edit
        edits = edit["changes"][uri]
    ranges = []
    for change in edits:
        start = offset(text, change["range"]["start"])
        end = offset(text, change["range"]["end"])
        assert start <= end and isinstance(change["newText"], str), change
        ranges.append((start, end, change["newText"]))
    ranges.sort(reverse=True)
    assert all(ranges[i][0] >= ranges[i + 1][1] and ranges[i][0] != ranges[i + 1][0]
               for i in range(len(ranges) - 1)), ranges
    for start, end, replacement in ranges:
        text = text[:start] + replacement + text[end:]
    return text


def expected_action(uri, version, header, versioned):
    zero = {"line": 0, "character": 0}
    edits = [{"range": {"start": zero, "end": zero}, "newText": f"#include <{header}>\r\n"}]
    edit = ({"documentChanges": [{"textDocument": {"uri": uri, "version": version}, "edits": edits}]}
            if versioned else {"changes": {uri: edits}})
    return {"title": f"Include header {header} for unresolved symbol", "kind": "quickfix", "edit": edit}


def exercise(executable, root, versioned):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "main.cpp"
    source.write_bytes(SOURCE.encode("utf-8"))
    uri = source.as_uri()
    alias = uri.replace("file:///", "file://localhost/", 1)
    # Real project selection material only; the service need not invoke
    # these compile commands to test explicit normalized observations.
    database = [{"directory": str(root), "file": str(source),
                 "arguments": ["cxc", "-std=c++29", str(source)],
                 "target": target, "configuration": profile}
                for target, profile in (("cpu", "debug"), ("alternate", "debug"), ("cpu", "release"))]
    (root / "compile_commands.json").write_text(json.dumps(database), encoding="utf-8")
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    queries, imports, selections = [], [], []
    applied = []
    try:
        initialization = {"rootUri": root.as_uri(), "capabilities": {
            "workspace": {"workspaceEdit": {"documentChanges": versioned}}}}
        initialized = client.request("initialize", initialization)
        assert initialized["capabilities"]["codeActionProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 3, "text": SOURCE}})

        def select(target, profile, accepted):
            params = {"target": target, "configuration": profile, "source": uri,
                      "snapshot": client.request("typeServer/getSnapshot")}
            result = client.request("cx/selectProjectContext", params)
            assert result["selected"] is accepted, result
            if accepted:
                assert result["context"]["target"] == target and result["context"]["configuration"] == profile, result
            selections.append((params, result))
            return {"target": target, "profile": profile} if accepted else {}

        def row(text, header, **fields):
            return {"range": symbol_range(text), "origin": {
                "kind": "header", "name": header, "style": "angle"}, **fields}

        def import_facts(text, version, context):
            snapshot = client.request("typeServer/getSnapshot")
            rows = [
                row(text, "legacy.hpp"),
                row(text, "anchored.hpp", uri=alias, version=version, sourceText=text,
                    context={"target": "cpu", "profile": "debug"}),
                row(text, "wrong-uri.hpp", uri=(root / "other.cpp").as_uri()),
                row(text, "stale.hpp", version=version - 1),
                row(text, "float.hpp", version=float(version)),
                row(text, "old-text.hpp", sourceText="Else\n"),
                row(text, "other-target.hpp", context={"target": "alternate"}),
                row(text, "other-profile.hpp", context={"profile": "release"}),
                row(text, "bad-context.hpp", context=False),
                row(text, "bad-target.hpp", context={"target": 3}),
            ]
            facts = {"format": "cx-editor-facts/1", "provider": "import-observation-fixture",
                     "snapshot": snapshot, "documents": {uri: {
                         "language": "cpp", "version": version, "sourceText": text,
                         "unresolvedSymbols": rows}}}
            params = {"facts": facts, "context": context}
            result = client.request("cx/updateFacts", params)
            assert result["accepted"] and result["snapshot"] > snapshot, result
            imports.append((params, result))

        def query(text, version):
            params = {"textDocument": {"uri": uri, "version": version}, "range": symbol_range(text),
                      "context": {"only": ["quickfix"], "diagnostics": []}}
            result = client.request(METHOD, params)
            queries.append((params, result))
            return [action for action in result if action.get("title", "").startswith(
                    ("Include header ", "Import module "))]

        for target, profile, selected, headers in (
            ("cpu", "debug", True, ["legacy.hpp", "anchored.hpp"]),
            ("alternate", "debug", True, ["legacy.hpp", "other-target.hpp"]),
            ("cpu", "release", True, ["legacy.hpp", "other-profile.hpp"]),
            ("missing", "debug", False, ["legacy.hpp"]),
        ):
            context = select(target, profile, selected)
            import_facts(SOURCE, 3, context)
            actions = query(SOURCE, 3)
            assert actions == [expected_action(uri, 3, h, versioned) for h in headers], actions
            for action, header in zip(actions, headers):
                modified = apply_owned_text(SOURCE, uri, 3, action["edit"], versioned)
                assert modified == f"#include <{header}>\r\n" + SOURCE, modified
                applied.append({"context": context, "action": action, "result": modified})
            assert source.read_bytes() == SOURCE.encode("utf-8")

        # Apply one fresh actual response to the owned fixture text and
        # notify the same session, not a real project or outside file.
        context = select("cpu", "debug", True)
        import_facts(SOURCE, 3, context)
        chosen = query(SOURCE, 3)[1]
        assert chosen == expected_action(uri, 3, "anchored.hpp", versioned), chosen
        changed = apply_owned_text(SOURCE, uri, 3, chosen["edit"], versioned)
        assert changed == "#include <anchored.hpp>\r\n" + SOURCE
        source.write_bytes(changed.encode("utf-8"))
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 4},
                    "contentChanges": [{"text": changed}]})
        assert query(changed, 4) == []
        import_facts(changed, 4, context)
        remaining = query(changed, 4)
        assert [a["title"] for a in remaining] == ["Include header legacy.hpp for unresolved symbol"], remaining
        assert source.read_bytes() == changed.encode("utf-8")
        applied.append({"context": context, "action": chosen, "result": changed, "sentDidChange": True})

        client.assert_trace([(initialization, initialized)], "initialize")
        client.assert_trace(selections, "cx/selectProjectContext")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(queries, METHOD)
    finally:
        client.close()
        (root / "applied-edits.jsonl").write_text(
            "".join(json.dumps(row, ensure_ascii=False) + "\n" for row in applied), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    for mode, versioned in (("plain", False), ("versioned", True)):
        exercise(args.cxlsp.resolve(), args.directory.resolve() / mode, versioned)
    print("CXLSP import observation binding, owned-text application and protocol trace PASS")


if __name__ == "__main__":
    main()
