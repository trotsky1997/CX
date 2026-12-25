#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC classified conversion observations in current editor queries."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_semantic_partial_cli import point

FIXTURE = Path(__file__).parent / "cxc_native_conversion_evidence_fixture.cpp"


def produce(compiler, source, text, arg, evidence):
    source.write_bytes(text.encode("utf-8"))
    finished = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                               "-std=c++29", f"-DARG={arg}", str(source)],
                              cwd=source.parent, capture_output=True, check=True, timeout=120)
    evidence.write_bytes(finished.stdout)
    evidence.with_suffix(".stderr.txt").write_bytes(finished.stderr)
    report = json.loads(finished.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    types = {row["id"]: row for row in report["types"]}
    actual = {}
    expected = {"to_char": "integer-range-exclusion" if arg == "1" else "float-to-int-domain",
                "to_int": "float-to-int-domain", "to_float": "float-width-reduction", "wider": None}
    for name, kind in expected.items():
        offset = text.index("return value;", text.index(name)) + 7
        pos = point(text, offset)
        rows = [obs for obs in report["observations"]
                if obs["line"] == pos["line"] + 1 and obs["column"] == pos["character"] + 1
                and obs.get("conversion")]
        if kind is None:
            assert not rows, rows
            actual[name] = None
            continue
        assert len(rows) == 1 and rows[0]["conversion"]["kind"] == kind, rows
        row = rows[0]
        assert (source.parent / row["file"]).resolve() == source.resolve()
        c = row["conversion"]
        actual[name] = (kind, row["computed"], c["destination"],
                        types[row["computed"]]["spelling"], types[c["destination"]]["spelling"])
    return report, actual


def exercise(executable, root, evidence, text, source, a, b):
    evidence.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    docs = {uri: {"version": 7, "text": text}}
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    trace = {}

    def request(method, params, error=None):
        result = client.request(method, params, expected_error=error)
        trace.setdefault(method, []).append((params, error if error is not None else result))
        return result

    def current():
        return client.request("typeServer/getSnapshot")

    def unit(report, bytes_text=text):
        return {"status": "collected", "source": str(source), "sourceText": bytes_text,
                "directory": str(root), "report": report}

    def material(units, direct=False, stale=False):
        bindings = deepcopy(docs)
        if stale:
            bindings[uri]["text"] = "obsolete buffer"
        before = current()
        result = request("cx/updateCxcFacts", {"snapshot": before, "directory": str(root),
                         "documents": bindings, "report": units if direct else
                         {"format": "cx-compile-facts/1", "units": units}}, -32802 if stale else None)
        if not stale:
            assert result["accepted"] and result["snapshot"] > before
            return result["snapshot"]

    def check(snapshot, reports):
        for name in ("to_char", "to_int", "to_float", "wider"):
            offset = text.index("return value;", text.index(name)) + 7
            params = {"snapshot": snapshot, "textDocument": {"uri": uri, "version": 7},
                      "position": point(text, offset)}
            answer = request("cx/nativeConversion", params)
            assert answer["status"] == "ok" and answer["snapshot"] == snapshot, answer
            expected = {report[1][name] for report in reports if report[1][name] is not None}
            observed = set()
            for row in answer["materials"]:
                for relation in row["conversions"]:
                    assert relation["origin"] == "cxc.editor-facts.v1"
                    assert (root / relation["reportUnit"]).resolve() == source.resolve()
                    assert row["reportUnit"] == relation["reportUnit"]
                    assert row["typeId"] == relation["sourceTypeId"]
                    assert relation["sourceType"] == row["computed"]
                    assert relation["sourceType"]["reportTypeId"] == relation["sourceTypeId"]
                    assert relation["destinationType"]["reportTypeId"] == relation["destinationTypeId"]
                    observed.add((relation["kind"], relation["sourceTypeId"], relation["destinationTypeId"],
                                  relation["sourceType"]["spelling"], relation["destinationType"]["spelling"]))
            assert observed == expected, (observed, expected)
            assert answer["conversionStatus"] == ("recorded" if expected else "unavailable"), answer

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", **docs[uri]}})
        ua, ub = unit(a[0]), unit(b[0])
        first = material([ua])
        check(first, [a])
        check(material([ub]), [b])
        check(material([ua, ua]), [a])
        snap = material([ua, ub]); check(snap, [a, b])
        check(material([ub, ua]), [b, a])
        check(material([ua, unit(b[0], "obsolete source")]), [a])
        stale_query = {"snapshot": first, "textDocument": {"uri": uri, "version": 7},
                       "position": point(text, text.index("return value;") + 7)}
        assert request("cx/nativeConversion", stale_query)["status"] == "stale"
        material([ua, ub], stale=True)
        check(material(a[0], direct=True), [a])
        current_snap = material([ua, ub])
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": text + "\n"}]})
        stale_query["snapshot"] = current_snap
        assert request("cx/nativeConversion", stale_query)["status"] == "stale"
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    text = FIXTURE.read_bytes().decode("utf-8")
    source = root / "conversion.cpp"
    a = produce(args.compiler.resolve(), source, text, "1", root / "native-int.json")
    b = produce(args.compiler.resolve(), source, text, "2.5", root / "native-double.json")
    exercise(args.cxlsp.resolve(), root, root / "cxlsp", text, source, a, b)
    exercise(args.cxtsp.resolve(), root, root / "cxtsp", text, source, a, b)
    print("Actual native classified conversion evidence RPC traces PASS")


if __name__ == "__main__":
    main()
