#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual source-bound declaration hover qualifier conflicts across compiler contexts."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_semantic_partial_cli import point

FIXTURE = Path(__file__).parent / "cxc_native_hover_qualifier_conflict_fixture.cpp"
NAMES = ("variable", "conditional", "stable_const", "stable_noexcept")


def produce(compiler, source, text, enabled, evidence):
    source.write_bytes(text.encode("utf-8"))
    compiled = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
                              "-DNATIVE_DECL=" + ("constexpr" if enabled else ""),
                              "-DNATIVE_NOEXCEPT_FLAG=" + ("true" if enabled else "false"),
                              str(source)],
                             cwd=source.parent, capture_output=True, check=True, timeout=120)
    evidence.write_bytes(compiled.stdout)
    evidence.with_suffix(".stderr.txt").write_bytes(compiled.stderr)
    report = json.loads(compiled.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    for name in NAMES:
        rows = [obs for obs in report["observations"] if obs.get("kind") == "declaration" and
                entities.get(obs.get("entity"), {}).get("name") == name]
        assert len(rows) == 1, rows
        row = rows[0]
        assert row["extent"] == "byte-range"
        physical = row["range"]
        assert (source.parent / physical["file"]).resolve() == source.resolve()
        assert text.encode("utf-8")[physical["beginByte"]:physical["endByte"]].decode() == name
        entity = entities[row["entity"]]
        if name in ("variable", "conditional"):
            assert entity["constexprState"] == (2 if enabled else 1)
            if name == "conditional":
                assert entity["noexceptState"] == (2 if enabled else 1)
        elif name == "stable_const":
            assert entity["constexprState"] == 2
        else:
            assert entity["noexceptState"] == 2
    return report


def exercise(executable, root, source, text, true_report, false_report):
    evidence = root / "cxlsp"
    evidence.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    docs = {uri: {"text": text, "version": 7}}
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    trace = {}

    def request(method, params, error=None):
        reply = client.request(method, params, expected_error=error)
        trace.setdefault(method, []).append((params, error if error is not None else reply))
        return reply

    def material(units, direct=False, stale=False):
        bindings = deepcopy(docs)
        if stale:
            bindings[uri]["text"] = "obsolete buffer"
        before = client.request("typeServer/getSnapshot")
        result = request("cx/updateCxcFacts", {"snapshot": before, "directory": str(root),
                         "documents": bindings, "report": units if direct else
                         {"format": "cx-compile-facts/1", "units": units}}, -32802 if stale else None)
        if not stale:
            assert result["accepted"] and result["snapshot"] > before

    def unit(report, recorded=text):
        return {"status": "collected", "source": str(source), "directory": str(root),
                "sourceText": recorded, "report": report}

    def check(positive, conflict):
        for name in NAMES:
            start = text.index(name)
            params = {"textDocument": {"uri": uri},
                      "position": point(text, start)}
            result = request("textDocument/hover", params)
            assert result["contents"]["kind"] == "plaintext" and result["range"] == {
                "start": point(text, start), "end": point(text, start + len(name))}
            lines = result["contents"]["value"].split("\n\n")
            if name in ("variable", "conditional"):
                if conflict:
                    assert "Declaration: constexpr differs across compiler contexts" in lines
                    assert "Declaration: constexpr" not in lines
                    if name == "conditional":
                        assert "Exception specification: noexcept differs across compiler contexts" in lines
                        assert "Exception specification: noexcept" not in lines
                else:
                    assert ("Declaration: constexpr" in lines) is positive
                    assert not any("differs across compiler contexts" in line for line in lines)
                    if name == "conditional":
                        assert ("Exception specification: noexcept" in lines) is positive
            else:
                assert not any("differs across compiler contexts" in line for line in lines)
                assert ("Declaration: constexpr" if name == "stable_const" else
                        "Exception specification: noexcept") in lines

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {"textDocument": {
            "hover": {"contentFormat": ["plaintext", "markdown"]}}}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", **docs[uri]}})
        a, b = unit(true_report), unit(false_report)
        material([a]); check(True, False)
        material([b]); check(False, False)
        material([a, a]); check(True, False)
        material([a, b]); check(True, True)
        material([b, a]); check(True, True)
        material([a, unit(false_report, "obsolete source")]); check(True, False)
        material([a, b], stale=True)
        material(true_report, direct=True); check(True, False)
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "cxlsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "qualifiers.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    a = produce(args.compiler.resolve(), source, text, True, root / "native-positive.json")
    b = produce(args.compiler.resolve(), source, text, False, root / "native-negative.json")
    exercise(args.cxlsp.resolve(), root, source, text, a, b)
    print("Actual CXC native declaration hover qualifier conflict RPC traces PASS")


if __name__ == "__main__":
    main()
