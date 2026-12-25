#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future public expected-role context from genuine native CXC observations.

The explicitly labelled normalized mismatched-marker control is not a new
compiler report. Real raw reports are saved independently.
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_native_expected_context_fixture.cpp"
MARKERS = {"initializer", "call-argument", "return-value"}


def produce(compiler, source, text, artifact):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                             "-std=c++29", str(source)],
                            cwd=source.parent, capture_output=True, check=True, timeout=120)
    artifact.write_bytes(result.stdout)
    artifact.with_suffix(".stderr.txt").write_bytes(result.stderr)
    report = json.loads(result.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert Path(report["unit"]).resolve() == source.resolve()
    raw_text = text.encode("utf-8")
    types = {row["id"]: row for row in report["types"]}
    observed = {}
    for row in report["observations"]:
        marker = row.get("expectedContext")
        if marker not in MARKERS:
            continue
        assert marker not in observed and row["kind"] == "expression"
        assert row["extent"] == "byte-range" and row["expected"] in types
        span = row["range"]
        assert (source.parent / span["file"]).resolve() == source.resolve()
        assert raw_text[span["beginByte"]:span["endByte"]].decode("utf-8") == "input"
        start = len(raw_text[:span["beginByte"]].decode("utf-8"))
        end = len(raw_text[:span["endByte"]].decode("utf-8"))
        observed[marker] = {"range": {"start": point(text, start), "end": point(text, end)},
                            "type": types[row["expected"]], "raw": row}
    assert set(observed) == MARKERS, observed
    return report, observed


def exercise(compiler, executable, root, source, text, first):
    root.mkdir(parents=True, exist_ok=True)
    source.write_bytes(text.encode("utf-8"))
    uri = source.as_uri()
    client = InstrumentedClient(executable, source.parent, root / "rpc.jsonl")
    trace = defaultdict(list)

    def request(method, params, error=None):
        answer = client.request(method, params, expected_error=error)
        trace[method].append((params, error if error is not None else answer))
        return answer

    def material(report, content, version, error=None, units=None):
        snapshot = client.request("typeServer/getSnapshot")
        body = {"snapshot": snapshot, "directory": str(source.parent),
                "documents": {uri: {"text": content, "version": version}},
                "report": report if units is None else {"format": "cx-compile-facts/1", "units": units}}
        reply = request("cx/updateCxcFacts", body, error)
        if error is None:
            assert reply["accepted"] and reply["snapshot"] > snapshot, reply
            return reply["snapshot"]

    def unit(report, content):
        return {"status": "collected", "source": str(source), "directory": str(source.parent),
                "sourceText": content, "report": report}

    def params(snapshot, report, item, role=True):
        result = {"snapshot": snapshot, "reportUnit": report["unit"],
                  "reportTypeId": item["type"]["id"], "uri": uri,
                  "sourceRange": item["range"]}
        if role:
            result["role"] = "expected"
        return result

    def check(snapshot, material_pair):
        report, observed = material_pair
        for marker, item in observed.items():
            q = params(snapshot, report, item)
            answer = request("cx/typeOccurrences", q)
            rows = [r for r in answer["occurrences"] if r["range"] == item["range"]]
            assert len(rows) == 1, answer
            assert rows[0]["role"] == "expected" and rows[0]["expectedContext"] == marker
            assert rows[0]["spelling"] == item["type"]["spelling"]
            mixed = request("cx/typeOccurrences", params(snapshot, report, item, False))
            assert all("expectedContext" not in row for row in mixed["occurrences"]
                       if row["role"] != "expected")

    try:
        request("initialize", {"rootUri": source.parent.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                               "version": 7, "text": text}})
        current = material(first[0], text, 7)
        check(current, first)
        material(first[0], "contradictory binding", 7, error=-32802)
        check(current, first)
        # Real aggregate input, with the same native report attached to an
        # explicitly stale unit. Old bytes cannot replace the current row.
        current = material(first[0], text, 7, units=[unit(first[0], text),
                                                     unit(first[0], "obsolete source")])
        check(current, first)

        # Controlled normalized disagreement using the genuine expected type
        # identity and actual identifier extent. The changed marker below is
        # intentionally not attributed to CXC.
        item = first[1]["initializer"]
        ty = item["type"]
        normalized = {"kind": "cx.native-type/1", "provider": "cxc",
                      "origin": "cxc.editor-facts.v1", "reportUnit": first[0]["unit"],
                      "reportTypeId": ty["id"], "spelling": ty["spelling"],
                      "expectedContext": "initializer"}
        before = client.request("typeServer/getSnapshot")
        control = {"facts": {"format": "cx-editor-facts/1", "provider": "cxc",
                    "snapshot": before, "documents": {uri: {"version": 7, "sourceText": text,
                        "types": [{"range": item["range"], "expected": normalized,
                                   "cx": {"origin": "cxc.editor-facts.v1",
                                          "observationKind": "expression",
                                          "expectedContext": "return-value"}}]}}}}
        controlled = request("cx/updateFacts", control)
        assert controlled["accepted"], controlled
        answer = request("cx/typeOccurrences", params(controlled["snapshot"], first[0], item))
        assert answer["total"] == 1 and "expectedContext" not in answer["occurrences"][0], answer

        current = material(first[0], text, 7)
        check(current, first)
        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                                              "contentChanges": [{"text": changed}]})
        request("cx/typeOccurrences", params(current, first[0], item), -32802)
        material(first[0], text, 7, error=-32802)
        fresh = produce(compiler, source, changed, root / "native-edited.json")
        current = material(fresh[0], changed, 8)
        check(current, fresh)
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "main.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    first = produce(args.compiler.resolve(), source, text, root / "native-original.json")
    for label, binary in (("cxlsp", args.cxlsp), ("cxtsp", args.cxtsp)):
        exercise(args.compiler.resolve(), binary.resolve(), root / label, source, text, first)
    print("Expected context native raw two-client scoped acceptance PASS")


if __name__ == "__main__":
    main()
