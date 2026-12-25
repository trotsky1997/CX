#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC known function declaration exception specifications."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_semantic_partial_cli import point

FIXTURE = Path(__file__).parent / "cxc_native_exception_context_fixture.cpp"
NAMES = ("conditional", "fixed_true", "fixed_false", "ordinary", "independent")


def produce(compiler, source, text, flag, evidence):
    source.write_bytes(text.encode("utf-8"))
    compiled = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
                              f"-DNATIVE_NOEXCEPT_FLAG={flag}", str(source)],
                             cwd=source.parent, capture_output=True, check=True, timeout=120)
    evidence.write_bytes(compiled.stdout)
    evidence.with_suffix(".stderr.txt").write_bytes(compiled.stderr)
    report = json.loads(compiled.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    expected = {}
    for name in NAMES:
        observations = [obs for obs in report["observations"] if obs.get("kind") == "declaration"
                        and entities.get(obs.get("entity"), {}).get("name") == name]
        assert len(observations) == 1, observations
        row = observations[0]
        assert (source.parent / row["file"]).resolve() == source.resolve()
        position = point(text, text.index(name))
        assert row["line"] == position["line"] + 1 and row["column"] == position["character"] + 1
        entity = entities[row["entity"]]
        if entity["isFunction"] is not True:
            expected[name] = None
            continue
        native_type = types[row["declared"]]
        assert native_type["typeKindName"] == "function"
        assert "declaredNoexcept" not in row or type(row["declaredNoexcept"]) is bool
        expected[name] = (row["entity"], row["declared"], row.get("declaredNoexcept"),
                          entity["noexceptState"], native_type["typeAttributes"]["noexceptKind"])
    assert expected["conditional"][2] is True if flag == "true" else expected["conditional"][2] is None
    assert expected["conditional"][4] == ("nonthrowing" if flag == "true" else "potentially-throwing")
    assert expected["fixed_true"][2] is True and expected["fixed_false"][2] is None
    assert expected["independent"] is None
    return report, expected


def exercise(executable, root, evidence, source, text, a, b):
    evidence.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    docs = {uri: {"text": text, "version": 7}}
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    trace = {}

    def request(method, params, error=None):
        result = client.request(method, params, expected_error=error)
        trace.setdefault(method, []).append((params, error if error is not None else result))
        return result

    def current():
        return client.request("typeServer/getSnapshot")

    def unit(report, recorded=text):
        return {"status": "collected", "source": str(source), "sourceText": recorded,
                "directory": str(root), "report": report}

    def material(units, direct=False, stale=False):
        binding = deepcopy(docs)
        if stale:
            binding[uri]["text"] = "obsolete buffer"
        before = current()
        reply = request("cx/updateCxcFacts", {"snapshot": before, "directory": str(root),
                        "documents": binding, "report": units if direct else
                        {"format": "cx-compile-facts/1", "units": units}}, -32802 if stale else None)
        if not stale:
            assert reply["accepted"] and reply["snapshot"] > before
            return reply["snapshot"]

    def check(snapshot, active):
        for name in NAMES:
            params = {"snapshot": snapshot, "textDocument": {"uri": uri, "version": 7},
                      "typeRole": "declared", "position": point(text, text.index(name))}
            answer = request("cx/nativeConstraints", params)
            assert answer["snapshot"] == snapshot and answer["satisfiability"] == "unavailable", answer
            expected = {report[1][name] for report in active if report[1][name] is not None}
            actual = set()
            for context in answer["contexts"]:
                if "exceptionContext" not in context:
                    continue
                item = context["exceptionContext"]
                assert item["origin"] == "cxc.editor-facts.v1"
                assert (root / item["reportUnit"]).resolve() == source.resolve()
                assert item["reportUnit"] == context["reportUnit"]
                assert item["reportTypeId"] == context["typeId"]
                assert item["provenance"]["entityNoexceptState"] == "entities[].noexceptState"
                assert item["provenance"]["typeNoexceptKind"] == "types[].typeAttributes.noexceptKind"
                actual.add((item["reportEntityId"], item["reportTypeId"], item.get("declaredNoexcept"),
                            item["entityNoexceptState"], item["typeNoexceptKind"]))
            assert expected == actual, (expected, actual)
            if expected:
                assert answer["status"] == "ok"
            if name == "conditional":
                wrong_role = request("cx/nativeConstraints", {**params, "typeRole": "computed"})
                assert all("exceptionContext" not in item for item in wrong_role["contexts"])

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", **docs[uri]}})
        ua, ub = unit(a[0]), unit(b[0])
        first = material([ua]); check(first, [a])
        check(material([ub]), [b])
        check(material([ua, ua]), [a])
        check(material([ua, ub]), [a, b])
        check(material([ub, ua]), [b, a])
        check(material([ua, unit(b[0], "obsolete source")]), [a])
        stale_query = {"snapshot": first, "textDocument": {"uri": uri, "version": 7},
                       "typeRole": "declared", "position": point(text, text.index("conditional"))}
        assert request("cx/nativeConstraints", stale_query)["status"] == "stale"
        material([ua, ub], stale=True)
        check(material(a[0], direct=True), [a])
        newest = material([ua, ub])
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": text + "\n"}]})
        stale_query["snapshot"] = newest
        request("cx/nativeConstraints", stale_query, -32802)
        for method, pairs in trace.items():
            client.assert_trace(pairs, method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    options = parser.parse_args()
    root = options.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "exception.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    compiler = options.compiler.resolve()
    first = produce(compiler, source, text, "true", root / "native-true.json")
    second = produce(compiler, source, text, "false", root / "native-false.json")
    exercise(options.cxlsp.resolve(), root, root / "cxlsp", source, text, first, second)
    exercise(options.cxtsp.resolve(), root, root / "cxtsp", source, text, first, second)
    print("Actual native declaration exception context RPC traces PASS")


if __name__ == "__main__":
    main()
