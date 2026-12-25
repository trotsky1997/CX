#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh CXLSP/CXTSP exact snapshot ambiguity from actual CXC materials.

The explicit source-map fixture below is separately labeled normalized
provider input, not a compiler-produced Cpp2 aggregate map.
"""
import argparse
import json
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_aggregate_snapshots_fixture.cpp"
ROLES = ("declaredType", "computedType", "expectedType")


def extent(text, name, use=False):
    at = text.rindex(name) if use else text.index(name)
    return {"start": point(text, at), "end": point(text, at + len(name))}


def produce(compiler, source, text, macro, evidence):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         f"-DSHARED={macro}", str(source)],
        cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    actual = {}
    expected = {"independent": ("long int", None, None),
                "shared": ("int" if macro == "1" else "double", None, None),
                "use": (("int" if macro == "1" else "double"),) * 3}
    encoded = text.encode("utf-8")
    for row in report["observations"]:
        if row.get("extent") != "byte-range" or row.get("entity") not in entities:
            continue
        entity = entities[row["entity"]]
        name = entity["name"]
        if name not in ("independent", "shared"):
            continue
        key = "use" if row["kind"] == "expression" else name
        assert key in expected and key not in actual, row
        raw = row["range"]
        assert (source.parent / raw["file"]).resolve() == source.resolve()
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == name
        wanted = text.rindex(name) if key == "use" else text.index(name)
        assert len(prefix) == wanted
        values = tuple(types[row[role]]["spelling"] if row.get(role) is not None else None
                       for role in ("declared", "computed", "expected"))
        assert values == expected[key], (key, values, expected[key])
        actual[key] = values
    assert actual == expected
    return report, actual


def unit(root, source, report, content):
    return {"status": "collected", "source": str(source), "directory": str(root),
            "sourceText": content, "report": report}


def aggregate(units):
    return {"format": "cx-compile-facts/1", "units": units}


def binding(uri, text, version):
    return {uri: {"text": text, "version": version}}


def open_doc(client, file, text, version, language="cpp"):
    client.send("textDocument/didOpen", {"textDocument": {
        "uri": file.as_uri(), "languageId": language, "version": version, "text": text}})


def init_session(client, root):
    init = {"rootUri": root.as_uri(), "capabilities": {}}
    initialized = client.request("initialize", init)
    client.send("initialized", {})
    return init, initialized


def exercise(compiler, executable, root, native_tsp):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "aggregate-snapshots.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    a, observed_a = produce(compiler, source, text, "1", root / "native-a.json")
    b, observed_b = produce(compiler, source, text, "2.5", root / "native-b.json")
    assert observed_a["independent"] == observed_b["independent"]
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    material_requests, snapshots = [], []
    try:
        init = init_session(client, root)
        open_doc(client, source, text, 7)

        def material(units, current=text, version=7, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": binding(uri, current, version), "report": aggregate(units)}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            material_requests.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot and reply["documents"] == 1
                return reply["snapshot"]

        def query(target, snapshot, version=7):
            params = {"textDocument": {"uri": uri, "version": version},
                      "range": target, "snapshot": snapshot}
            reply = client.request("cx/typeSnapshot", params)
            snapshots.append((params, reply))
            if native_tsp and reply["status"] != "staleSnapshot":
                assert reply["provider"] == "cxtsp"
            return reply

        def assert_roles(reply, expected, ambiguous=()):
            assert reply["status"] == ("typeAmbiguous" if ambiguous else "ok"), reply
            assert reply.get("ambiguousTypes", []) == list(ambiguous), reply
            for role, spelling in zip(ROLES, expected):
                item = reply[role]
                if spelling is None:
                    assert item is None, reply
                else:
                    assert item["kind"] == "cx.native-type/1" and item["spelling"] == spelling
                    assert item["origin"] == "cxc.editor-facts.v1" and "reportTypeId" in item

        def check(snapshot, context, conflict=False, version=7, current=text):
            d = query(extent(current, "shared"), snapshot, version)
            u = query(extent(current, "shared", use=True), snapshot, version)
            i = query(extent(current, "independent"), snapshot, version)
            if conflict:
                assert_roles(d, (None, None, None), ("declaredType",))
                assert_roles(u, (None, None, None), ROLES)
            else:
                assert_roles(d, context["shared"])
                assert_roles(u, context["use"])
            assert_roles(i, context["independent"])

        ua, ub = unit(root, source, a, text), unit(root, source, b, text)
        check(material([ua]), observed_a)
        check(material([ub]), observed_b)
        check(material([ua, ua]), observed_a)
        check(material([ua, ub, ua]), observed_a, conflict=True)
        check(material([ub, ua, ub]), observed_b, conflict=True)
        snapshot = material([ua, unit(root, source, b, "obsolete bytes")])
        check(snapshot, observed_a)
        material([ua], current="obsolete binding", error=-32802)
        check(snapshot, observed_a)

        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        assert query(extent(text, "shared"), snapshot)["status"] == "staleSnapshot"
        material([ua], error=-32802)
        fresh, observed_fresh = produce(compiler, source, changed, "2.5", root / "native-edited.json")
        snap = material([unit(root, source, fresh, changed), ua], current=changed, version=8)
        check(snap, observed_fresh, version=8, current=changed)

        client.assert_trace([init], "initialize")
        client.assert_trace(material_requests, "cx/updateCxcFacts")
        client.assert_trace(snapshots, "cx/typeSnapshot")
    finally:
        client.close()


def mapped_control(compiler, executable, root):
    """Explicit normalized map fixture, not an actual Cpp2 producer/mapping."""
    root.mkdir(parents=True, exist_ok=True)
    generated = root / "mapped-generated.cpp"
    original = root / "mapped-control.cpp2"
    original_text = "shared: int = 0;\n"
    original.write_bytes(original_text.encode("utf-8"))
    text = FIXTURE.read_bytes().decode("utf-8")
    a, _ = produce(compiler, generated, text, "1", root / "native-map-control-a.json")
    b, _ = produce(compiler, generated, text, "2.5", root / "native-map-control-b.json")
    gen_uri, orig_uri = generated.as_uri(), original.as_uri()
    gen_range = extent(text, "shared", use=True)
    orig_range = extent(original_text, "shared")
    client = InstrumentedClient(executable, root, root / "protocol-explicit-map-control.jsonl")
    requests, queries = [], []
    try:
        init = init_session(client, root)
        open_doc(client, generated, text, 7)

        def send_report(report, documents, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": documents, "report": report}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            requests.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot
                return reply["snapshot"]

        def query(uri, target, version, snapshot):
            params = {"textDocument": {"uri": uri, "version": version},
                      "range": target, "snapshot": snapshot}
            reply = client.request("cx/typeSnapshot", params)
            queries.append((params, reply))
            return reply

        # Capture exact native owning type values from real CXTSP source
        # snapshot replies, not guessed type IDs or hand-written spellings.
        values = []
        gen_docs = binding(gen_uri, text, 7)
        for report in (a, b):
            snap = send_report(aggregate([unit(root, generated, report, text)]), gen_docs)
            result = query(gen_uri, gen_range, 7, snap)
            assert result["status"] == "ok" and all(result[role] for role in ROLES)
            values.append({role: result[role] for role in ROLES})
        value_a, value_b = values
        assert value_a["declaredType"] != value_b["declaredType"]

        open_doc(client, original, original_text, 11, language="cpp2")
        documents = {**gen_docs, **binding(orig_uri, original_text, 11)}
        # The test supplies exact normalized mapping and synthetic direct
        # Cpp2 observations. Their type records originate from actual CXC
        # snapshot replies above; their original-document association is a
        # fixture control, not evidence of a real Cpp2 compilation.
        generated_rows = [{"range": gen_range, "declared": value_a["declaredType"],
                           "computed": value_a["computedType"], "expected": value_a["expectedType"],
                           "cx": {"rangeMeaning": "compiler-identifier-byte-range"}}]

        def normalized(direct):
            return {"format": "cx-editor-facts/1", "provider": "explicit-map-control",
                    "language": "cpp", "documents": {
                        gen_uri: {"version": 7, "sourceText": text, "language": "cpp",
                                  "types": generated_rows},
                        orig_uri: {"version": 11, "sourceText": original_text, "language": "cpp2",
                                   "types": [{"range": orig_range, "declared": item} for item in direct]}},
                    "sourceMaps": [{"generatedUri": gen_uri, "generatedRange": gen_range,
                                    "originalUri": orig_uri, "originalRange": orig_range}]}

        def assert_mapped(item, role, snapshot):
            assert item["spelling"] == value_a[role]["spelling"]
            assert item["sourceMapping"] == {"kind": "exact", "generatedUri": gen_uri,
                "generatedRange": gen_range, "originalUri": orig_uri,
                "originalRange": orig_range, "snapshot": snapshot}, item

        snap = send_report(normalized([]), documents)
        result = query(orig_uri, orig_range, 11, snap)
        assert result["status"] == "ok"
        for role in ROLES:
            assert_mapped(result[role], role, snap)
        for order in ([value_a["declaredType"], value_b["declaredType"], value_a["declaredType"]],
                      [value_b["declaredType"], value_a["declaredType"]]):
            snap = send_report(normalized(order), documents)
            result = query(orig_uri, orig_range, 11, snap)
            assert result["status"] == "typeAmbiguous" and result["ambiguousTypes"] == ["declaredType"]
            assert result["declaredType"] is None, result
            for role in ("computedType", "expectedType"):
                assert_mapped(result[role], role, snap)

        client.send("textDocument/didChange", {"textDocument": {"uri": orig_uri, "version": 12},
                    "contentChanges": [{"text": original_text + "// edited\n"}]})
        assert query(orig_uri, orig_range, 11, snap)["status"] == "staleSnapshot"
        send_report(normalized(order), documents, error=-32802)
        client.assert_trace([init], "initialize")
        client.assert_trace(requests, "cx/updateCxcFacts")
        client.assert_trace(queries, "cx/typeSnapshot")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--cxtsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), root / "cxlsp", False)
    exercise(args.compiler.resolve(), args.cxtsp.resolve(), root / "cxtsp", True)
    mapped_control(args.compiler.resolve(), args.cxtsp.resolve(), root / "explicit-map-control")
    print("CXLSP/CXTSP actual aggregate snapshot ambiguity and explicit map control trace PASS")


if __name__ == "__main__":
    main()
