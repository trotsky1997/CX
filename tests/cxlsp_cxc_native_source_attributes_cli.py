#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future fresh CXLSP/CXTSP source snapshots of actual native CXC attributes.

Ordinary syntax/editor facts only: no fixture program is executed. Every
expected row is selected independently from the real report's entity/type
table and exact physical identifier range, not reconstructed from C++ spelling.
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

TESTS = Path(__file__).parent
CASES = (
    ("declaration_context", ("-DNATIVE_STORAGE=static", "-DNATIVE_CONSTEXPR=constexpr"),
     ("-DNATIVE_STORAGE=extern", "-DNATIVE_CONSTEXPR="),
     ("changing_storage", "changing_constexpr", "independent_thread", "ordinary_value")),
    ("array_attributes", ("-DNATIVE_BOUND=3",), ("-DNATIVE_BOUND=5",),
     ("changing_array", "independent_unknown", "independent_known")),
    ("function_attributes", ("-DNATIVE_CV=const",), ("-DNATIVE_CV=",),
     ("changing_method", "independent_method", "independent_variadic")),
    ("member_owner", ("-DNATIVE_OWNER=First",), ("-DNATIVE_OWNER=Second",),
     ("changing_member", "independent_member", "independent_pointer")),
    ("vector_attributes", ("-DNATIVE_BYTES=8",), ("-DNATIVE_BYTES=16",),
     ("changing_vector", "independent_vector", "independent_scalar")),
    ("fundamental_attributes", ("-DNATIVE_SCALAR=int",), ("-DNATIVE_SCALAR=double",),
     ("changing_scalar", "independent_const", "independent_unsigned")),
)
ENTITY_FIELDS = ("storageFlags", "constexprState", "isVariable", "isFunction")
ATTR_FIELDS = {
    "array_attributes": ("arrayBoundKind", "arrayBound", "variablyModified", "runtimeSized"),
    "function_attributes": ("functionCv", "unprototyped", "variadic", "noexceptKind"),
    "vector_attributes": ("vectorBoundKind", "vectorBound", "extendedVector"),
    "fundamental_attributes": ("fundamentalKind", "target"),
}


def extent(text, name):
    start = text.index(name)
    return {"start": point(text, start), "end": point(text, start + len(name))}


def produce(compiler, source, text, flags, names, artifact):
    source.write_bytes(text.encode("utf-8"))
    result = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         *flags, str(source)],
        cwd=source.parent, capture_output=True, check=True, timeout=120)
    artifact.write_bytes(result.stdout)
    artifact.with_suffix(".stderr.txt").write_bytes(result.stderr)
    report = json.loads(result.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    assert Path(report["unit"]).resolve() == source.resolve()
    types = {row["id"]: row for row in report["types"]}
    entities = {row["id"]: row for row in report["entities"]}
    observed = {}
    raw_text = text.encode("utf-8")
    for obs in report["observations"]:
        entity = entities.get(obs.get("entity"))
        if obs.get("kind") != "declaration" or not entity or entity.get("name") not in names:
            continue
        name = entity["name"]
        assert name not in observed and obs["extent"] == "byte-range"
        span = obs["range"]
        assert (source.parent / span["file"]).resolve() == source.resolve()
        assert raw_text[span["beginByte"]:span["endByte"]].decode("utf-8") == name
        assert len(raw_text[:span["beginByte"]].decode("utf-8")) == text.index(name)
        ty = types[obs["declared"]]
        item = {"entity": entity, "type": ty}
        if "owner" in ty:
            item["owner"] = types[ty["owner"]]
        observed[name] = item
    assert set(observed) == set(names), observed
    return report, observed


def check_raw_pair(case, first, second):
    a, b = first[1], second[1]
    if case == "declaration_context":
        assert [a["changing_storage"]["entity"]["storageFlags"],
                b["changing_storage"]["entity"]["storageFlags"]] == [1, 2]
        assert [a["changing_constexpr"]["entity"]["constexprState"],
                b["changing_constexpr"]["entity"]["constexprState"]] == [2, 1]
        assert a["independent_thread"]["entity"]["storageFlags"] == 5
        assert a["ordinary_value"]["entity"]["storageFlags"] == 0
    elif case == "array_attributes":
        assert [a["changing_array"]["type"]["typeAttributes"]["arrayBound"],
                b["changing_array"]["type"]["typeAttributes"]["arrayBound"]] == [3, 5]
        attr = a["independent_unknown"]["type"]["typeAttributes"]
        assert attr["arrayBoundKind"] == "unknown" and "arrayBound" not in attr
        assert a["independent_known"]["type"]["typeAttributes"]["arrayBound"] == 7
    elif case == "function_attributes":
        assert [a["changing_method"]["type"]["typeAttributes"]["functionCv"],
                b["changing_method"]["type"]["typeAttributes"]["functionCv"]] == [1, 0]
        assert a["independent_variadic"]["type"]["typeAttributes"]["variadic"] is True
    elif case == "member_owner":
        assert a["changing_member"]["owner"]["spelling"] != b["changing_member"]["owner"]["spelling"]
        assert a["changing_member"]["type"]["element"] == b["changing_member"]["type"]["element"]
        assert "owner" not in a["independent_pointer"]["type"]
    elif case == "fundamental_attributes":
        aa = a["changing_scalar"]["type"]["typeAttributes"]
        bb = b["changing_scalar"]["type"]["typeAttributes"]
        assert aa["fundamentalKind"] != bb["fundamentalKind"]
        assert aa["target"] == bb["target"] == 0
        assert a["independent_const"]["type"]["cv"] == b["independent_const"]["type"]["cv"] == 1
    else:
        assert [a["changing_vector"]["type"]["typeAttributes"]["vectorBound"],
                b["changing_vector"]["type"]["typeAttributes"]["vectorBound"]] == [2, 4]
        assert a["independent_vector"]["type"]["typeAttributes"]["vectorBound"] == 4


def declaration_key(context):
    return json.dumps([context["reportEntityId"], context["reportTypeId"],
                       *[context[field] for field in ENTITY_FIELDS]], sort_keys=True)


def raw_declaration_key(item):
    return json.dumps([item["entity"]["id"], item["type"]["id"],
                       *[item["entity"][field] for field in ENTITY_FIELDS]], sort_keys=True)


def assert_snapshot(case, name, result, source, expected, conflict, native_tsp):
    if native_tsp:
        assert result["provider"] == "cxtsp", result
    if conflict and name.startswith("changing_"):
        assert result["status"] == "typeAmbiguous" and result["declaredType"] is None, result
        assert result["ambiguousTypes"] == ["declaredType"], result
        return
    assert result["status"] == "ok", result
    native = result["declaredType"]
    ty = expected["type"]
    assert native["kind"] == "cx.native-type/1" and native["origin"] == "cxc.editor-facts.v1"
    assert Path(native["reportUnit"]).resolve() == source.resolve()
    assert native["reportTypeId"] == ty["id"] and native["spelling"] == ty["spelling"]
    if case == "member_owner":
        assert native["element"] == ty["element"]
        if "owner" in expected:
            assert native["owner"] == ty["owner"]
            owner = expected["owner"]
            assert native["ownerSpelling"] == owner.get("cppSpelling", owner["spelling"])
        else:
            assert "owner" not in native and "ownerSpelling" not in native
    elif case == "vector_attributes" and name == "independent_scalar":
        assert "vectorBoundKind" not in native.get("typeAttributes", {})
    else:
        raw = ty["typeAttributes"]
        current = native["typeAttributes"]
        for field in ATTR_FIELDS[case]:
            assert (field in current) == (field in raw), (field, current, raw)
            if field in raw:
                assert current[field] == raw[field], (field, current, raw)
        if case == "function_attributes":
            assert native["cv"] == ty["cv"] and native["refQualifier"] == ty["refQualifier"]
        if case == "fundamental_attributes":
            assert native["cv"] == ty["cv"]
            assert not {"abi", "sizeBytes", "signedness"} & current.keys()


def exercise(compiler, executable, root, source, text, case, names, first, second, flags_b, native_tsp):
    root.mkdir(parents=True, exist_ok=True)
    source.write_bytes(text.encode("utf-8"))
    uri = source.as_uri()
    client = InstrumentedClient(executable, source.parent, root / "rpc.jsonl")
    trace = defaultdict(list)

    def request(method, params, error=None):
        answer = client.request(method, params, expected_error=error)
        trace[method].append((params, error if error is not None else answer))
        return answer

    def unit(report, recorded=text):
        return {"status": "collected", "source": str(source), "directory": str(source.parent),
                "sourceText": recorded, "report": report}

    def material(units, current=text, version=7, direct=False, error=None):
        snapshot = client.request("typeServer/getSnapshot")
        body = {"snapshot": snapshot, "directory": str(source.parent),
                "documents": {uri: {"text": current, "version": version}},
                "report": units if direct else {"format": "cx-compile-facts/1", "units": units}}
        reply = request("cx/updateCxcFacts", body, error)
        if error is None:
            assert reply["accepted"] and reply["snapshot"] > snapshot, reply
            return reply["snapshot"]

    def params(name, snapshot, version, content):
        result = {"snapshot": snapshot, "textDocument": {"uri": uri, "version": version}}
        if case == "declaration_context":
            return {**result, "typeRole": "declared", "position": point(content, content.index(name))}
        return {**result, "range": extent(content, name)}

    method = "cx/nativeConstraints" if case == "declaration_context" else "cx/typeSnapshot"

    def check(snapshot, active, version=7, content=text):
        for name in names:
            query = params(name, snapshot, version, content)
            result = request(method, query)
            if case == "declaration_context":
                assert result["status"] == "ok" and result["satisfiability"] == "unavailable", result
                contexts = [row["declarationContext"] for row in result["contexts"]
                            if "declarationContext" in row]
                assert len(contexts) == len({declaration_key(row) for row in contexts})
                assert {declaration_key(row) for row in contexts} == {
                    raw_declaration_key(report[1][name]) for report in active}
                for row in contexts:
                    assert Path(row["reportUnit"]).resolve() == source.resolve()
                    assert row["origin"] == "cxc.editor-facts.v1"
                    for field in ENTITY_FIELDS:
                        assert row["provenance"][field] == "entities[]." + field
                    assert "storageDuration" not in row and "constantEvaluated" not in row
            else:
                assert_snapshot(case, name, result, source, active[0][1][name], len(active) > 1, native_tsp)

    try:
        request("initialize", {"rootUri": source.parent.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                                "version": 7, "text": text}})
        ua, ub = unit(first[0]), unit(second[0])
        initial = material([ua])
        check(initial, [first])
        check(material([ub]), [second])
        check(material([ua, ua]), [first])
        check(material([ua, ub]), [first, second])
        check(material([ub, ua]), [second, first])
        current = material([ua, unit(second[0], "obsolete source")])
        check(current, [first])
        material([ua], current="obsolete binding", error=-32802)
        check(current, [first])
        direct = material(first[0], direct=True)
        check(direct, [first])
        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                                                "contentChanges": [{"text": changed}]})
        old_query = params(names[0], direct, 7, text)
        if case == "declaration_context":
            request(method, old_query, -32802)
        else:
            assert request(method, old_query)["status"] == "staleSnapshot"
        material([ua], error=-32802)
        fresh = produce(compiler, source, changed, flags_b, names, root / "native-edited.json")
        snap = material([unit(fresh[0], changed), ua], current=changed, version=8)
        check(snap, [fresh], version=8, content=changed)
        for operation, pairs in trace.items():
            client.assert_trace(pairs, operation)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("compiler", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    for case, flags_a, flags_b, names in CASES:
        case_root = root / case
        case_root.mkdir()
        source = case_root / "main.cpp"
        text = (TESTS / ("cxc_native_" + case + "_fixture.cpp")).read_bytes().decode("utf-8")
        first = produce(args.compiler.resolve(), source, text, flags_a, names, case_root / "native-a.json")
        second = produce(args.compiler.resolve(), source, text, flags_b, names, case_root / "native-b.json")
        check_raw_pair(case, first, second)
        exercise(args.compiler.resolve(), args.cxlsp.resolve(), case_root / "cxlsp",
                 source, text, case, names, first, second, flags_b, False)
        exercise(args.compiler.resolve(), args.cxtsp.resolve(), case_root / "cxtsp",
                 source, text, case, names, first, second, flags_b, True)
        print(case + " actual two-client scoped acceptance PASS", flush=True)


if __name__ == "__main__":
    main()
