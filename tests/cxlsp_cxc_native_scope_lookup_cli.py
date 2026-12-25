#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future fresh dual public source-point scope lookup acceptance."""
import argparse
from collections import defaultdict
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_native_scope_lookup_fixture.cpp"


def position(row, text):
    line = text.splitlines()[row["line"] - 1].encode("utf-8")
    offset = row["column"] - 1
    assert 0 <= offset < len(line)
    assert line[offset:].startswith(row["name"].encode("utf-8"))
    return {"line": row["line"] - 1,
            "character": len(line[:offset].decode("utf-8").encode("utf-16-le")) // 2}


def produce(compiler, source, text, artifact):
    source.write_bytes(text.encode("utf-8"))
    run = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                          "-std=c++29", str(source)], cwd=source.parent,
                         capture_output=True, check=True, timeout=120)
    artifact.write_bytes(run.stdout)
    artifact.with_suffix(".stderr.txt").write_bytes(run.stderr)
    raw = json.loads(run.stdout)
    assert raw["format"] == "cxc.editor-facts.v1"
    assert Path(raw["unit"]).resolve() == source.resolve()
    stage = raw["scopeLookups"]
    assert stage["status"] == "computed" and stage["device"] == stage["requested"] == "cpu"
    rows = stage["rows"]
    assert {row["name"] for row in rows} == {"field", "method", "local", "ordinary"}
    assert len(rows) == 4
    for row in rows:
        assert row["extent"] == "point" and "range" not in row
        assert Path(row["file"]).resolve() == source.resolve()
        position(row, text)
        for field in ("scopeId", "resolvedScopeId", "matchCount", "unsupportedFlags"):
            assert type(row[field]) is int and row[field] >= 0
        if row["name"] == "local":
            assert row["state"] == "found" and row["matchCount"] == 1
        else:
            assert row["state"] == "unsupported" and row["matchCount"] == 0
            assert row["unsupportedFlags"] != 0
    return raw


def exercise(compiler, binary, root, source, text, original):
    root.mkdir(parents=True, exist_ok=True)
    source.write_bytes(text.encode("utf-8"))
    uri = source.as_uri()
    client = InstrumentedClient(binary, source.parent, root / "rpc.jsonl")
    traces = defaultdict(list)

    def request(method, params, error=None):
        answer = client.request(method, params, expected_error=error)
        traces[method].append((params, error if error is not None else answer))
        return answer

    def unit(raw, content):
        return {"status": "collected", "source": str(source), "directory": str(source.parent),
                "sourceText": content, "report": raw}

    def material(raw, content, version, units=None, error=None):
        before = client.request("typeServer/getSnapshot")
        body = {"snapshot": before, "directory": str(source.parent),
                "documents": {uri: {"text": content, "version": version}},
                "report": raw if units is None else {"format": "cx-compile-facts/1", "units": units}}
        result = request("cx/updateCxcFacts", body, error)
        if error is None:
            assert result["accepted"] and result["snapshot"] > before
            return result["snapshot"]

    def params(snapshot, version, point):
        return {"snapshot": snapshot, "textDocument": {"uri": uri, "version": version},
                "position": point}

    def lookup(p):
        answer = request("cx/nativeConstraints", p)
        assert answer["satisfiability"] == "unavailable"
        return [item for item in answer["contexts"] if "scopeLookupContext" in item]

    def check(snapshot, raw, content, version, probe_rows):
        stage = raw.get("scopeLookups", {})
        rows = stage.get("rows", []) if stage.get("status") == "computed" else []
        for candidate in probe_rows:
            point = position(candidate, content)
            p = params(snapshot, version, point)
            expected = [row for row in rows if row["name"] == candidate["name"]
                        and row.get("extent") == "point" and row.get("scopeId", -1) >= 0]
            result = lookup(p)
            assert len(result) == len(expected), (result, expected)
            for item, row in zip(result, expected):
                assert item["typeId"] is None, item
                assert item["range"] == {"start": point, "end": point}
                assert item["rangeMeaning"] == "compiler-source-point"
                assert item["reportUnit"] == raw["unit"]
                assert item["scopeLookupContext"] == {
                    "origin": "cxc.editor-facts.v1", "record": row,
                    "reportUnit": raw["unit"], "status": "computed",
                    "requested": stage["requested"], "device": stage["device"],
                    "sourceUri": uri, "sourceVersion": version}
            for role in ("declared", "computed", "expected"):
                assert not lookup({**p, "typeRole": role})
            assert not lookup({**p, "reportUnit": str(source.parent / "foreign.cpp")})
            assert not lookup({**p, "typeId": "1"})
            adjacent = {**point, "character": point["character"] + 1}
            assert not lookup(params(snapshot, version, adjacent))

    try:
        request("initialize", {"rootUri": source.parent.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                    "version": 7, "text": text}})
        probes = original["scopeLookups"]["rows"]
        first = material(original, text, 7)
        check(first, original, text, 7, probes)
        newest = material(original, text, 7, units=[unit(original, text), unit(original, text),
                                                   unit(original, "obsolete buffer")])
        check(newest, original, text, 7, probes)
        old = request("cx/nativeConstraints", params(first, 7, position(probes[0], text)))
        assert old["status"] == "stale" and old["contexts"] == []
        material(original, "contradictory binding", 7, error=-32802)
        check(newest, original, text, 7, probes)

        # Deliberately test-local raw-report mutations. These are NOT new CXC outputs.
        for name in ("failed", "empty", "absent", "unknown", "malformed"):
            control = deepcopy(original)
            stage = control["scopeLookups"]
            if name == "failed":
                stage["status"] = "failed"
            elif name == "empty":
                stage["rows"] = []
            elif name == "absent":
                control.pop("scopeLookups")
            elif name == "unknown":
                stage["rows"][0]["state"] = "unknown"
            else:
                stage["rows"][0]["scopeId"] = -1
            (root / ("controlled-" + name + ".json")).write_text(json.dumps(control), encoding="utf-8")
            check(material(control, text, 7), control, text, 7, probes)

        newest = material(original, text, 7)
        changed = "// edited revision\n" + text
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        request("cx/nativeConstraints", params(newest, 7, position(probes[0], text)), -32802)
        material(original, text, 7, error=-32802)
        fresh = produce(compiler, source, changed, root / "native-edited.json")
        fresh_rows = fresh["scopeLookups"]["rows"]
        snap = material(fresh, changed, 8)
        check(snap, fresh, changed, 8, fresh_rows)
        assert not lookup(params(snap, 8, {"line": 0, "character": 0}))
        for method, pairs in traces.items():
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
    source = root / "main.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    compiler = args.compiler.resolve()
    original = produce(compiler, source, text, root / "native-original.json")
    for name, executable in (("cxlsp", args.cxlsp), ("cxtsp", args.cxtsp)):
        exercise(compiler, executable.resolve(), root / name, source, text, original)
    print("Actual native source-point scope lookup dual RPC traces PASS")


if __name__ == "__main__":
    main()
