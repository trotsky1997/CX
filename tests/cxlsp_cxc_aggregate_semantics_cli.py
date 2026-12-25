#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual multi-context CXC partial semantic tokens through fresh CXLSP."""
import argparse
import json
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import decode, point
from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_aggregate_semantics_fixture.cpp"


def produce(compiler, source, text, first, tail, expected, destination):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         f"-DFIRST={first}", f"-DTAIL={tail}", str(source)],
        cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    destination.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    actual = {}
    encoded = text.encode("utf-8")
    for observation in report["observations"]:
        if observation.get("kind") != "declaration" or observation.get("extent") != "byte-range":
            continue
        entity = entities[observation["entity"]]
        name = entity["name"]
        assert name in expected and name not in actual, entity
        function = expected[name] == 4
        assert entity["isFunction"] is function and entity["isVariable"] is not function, entity
        raw = observation["range"]
        assert (source.parent / raw["file"]).resolve() == source.resolve()
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == name
        assert len(prefix) == text.index(name), raw
        at = point(text, len(prefix))
        actual[name] = (at["line"], at["character"], len(name), expected[name], 1)
    assert set(actual) == set(expected), actual
    return report, actual


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "aggregate-semantics.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    a, observed_a = produce(compiler, source, text, 1, "=0",
                            {"first": 5, "shared": 5}, root / "native-a.json")
    b, observed_b = produce(compiler, source, text, 0, "=0",
                            {"second": 5, "shared": 5}, root / "native-b.json")
    c, observed_c = produce(compiler, source, text, 1, "()",
                            {"first": 5, "shared": 4}, root / "native-c.json")
    assert observed_a["shared"][:3] == observed_b["shared"][:3] == observed_c["shared"][:3]
    assert observed_a["shared"] == observed_b["shared"] != observed_c["shared"]
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, fulls, ranges = [], [], []
    params = {"textDocument": {"uri": uri}}
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        legend = initialized["capabilities"]["semanticTokensProvider"]["legend"]
        assert legend["tokenTypes"][4:6] == ["function", "variable"]
        assert legend["tokenModifiers"][0] == "declaration"
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})

        def unit(report, bytes_text):
            return {"status": "collected", "source": str(source), "directory": str(root),
                    "sourceText": bytes_text, "report": report}

        def material(units, binding_text=text, version=7, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": {uri: {"text": binding_text, "version": version}},
                       "report": {"format": "cx-compile-facts/1", "units": units}}
            result = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else result))
            if error is None:
                assert result["accepted"] and result["snapshot"] > snapshot
                assert result["documents"] == 1
                assert any(item["code"] == "compile_facts_snapshot" for item in result["limitations"])

        def full():
            reply = client.request("textDocument/semanticTokens/full", params)
            fulls.append((params, reply))
            return reply["data"]

        def ranged(current, start, end):
            request = {**params, "range": {"start": point(current, start), "end": point(current, end)}}
            reply = client.request("textDocument/semanticTokens/range", request)
            ranges.append((request, reply))
            return reply["data"]

        def exact_name(current, name):
            start = current.index(name)
            return ranged(current, start, start + len(name))

        def check(current, expected, lexical):
            data = full()
            assert ranged(current, 0, len(current)) == data
            rows = decode(data)
            assert (0, 0, len("/* local comment */"), 10, 0) in rows
            for name in ("first", "second", "shared"):
                actual = exact_name(current, name)
                if name in expected:
                    native = expected[name]
                    assert actual == list(native), (name, actual, native)
                    assert rows.count(native) == 1, (name, rows)
                else:
                    assert actual == lexical[name], (name, actual, lexical[name])
            return data

        local = {name: exact_name(text, name) for name in ("first", "second", "shared")}
        ua, ub, uc = (unit(report, text) for report in (a, b, c))
        # Each context is independently observable before contradiction handling.
        material([uc])
        check(text, observed_c, local)
        material([ua])
        check(text, observed_a, local)
        material([ua, ub, ub])
        merged = dict(observed_a, **observed_b)
        merged_encoding = check(text, merged, local)
        material([ub, ua, ub])
        assert check(text, merged, local) == merged_encoding
        material([ua, ub, uc, ua])
        independent = {"first": observed_a["first"], "second": observed_b["second"]}
        check(text, independent, local)

        # The stale unit is a material-local omission, not authorization to
        # project the obsolete contradictory token.
        material([ua, unit(c, "obsolete")])
        check(text, observed_a, local)
        material([ua], binding_text="obsolete binding", error=-32802)
        check(text, observed_a, local)

        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        new_local = {name: exact_name(changed, name) for name in ("first", "second", "shared")}
        assert new_local == local
        check(changed, {}, new_local)
        material([ua], error=-32802)
        fresh, observed_fresh = produce(compiler, source, changed, 1, "()",
                                       {"first": 5, "shared": 4}, root / "native-edited.json")
        assert observed_fresh == observed_c
        material([unit(fresh, changed), ub], binding_text=changed, version=8)
        check(changed, observed_fresh, new_local)
        material([unit(fresh, changed), unit(c, text)], binding_text=changed, version=8)
        check(changed, observed_fresh, new_local)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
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
    print("CXLSP actual aggregate CXC partial semantic full/range trace PASS")


if __name__ == "__main__":
    main()
