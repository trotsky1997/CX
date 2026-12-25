#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CX producer contexts and CXTSP mapped role ambiguity."""
import argparse
from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess

from cxlsp_cxc_semantic_partial_cli import point
from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "cxc_mapped_type_conflict_public_fixture.cpp2"
ROLES = ("declaredType", "computedType", "expectedType")


def produce(cx, cxc, root, macro):
    """Run the actual producer under the selected native macro context."""
    root.mkdir(parents=True, exist_ok=True)
    source = root / "src" / "main.cpp2"
    source.parent.mkdir(exist_ok=True)
    original = FIXTURE.read_bytes().decode("utf-8")
    if source.exists():
        assert source.read_bytes().decode("utf-8") == original
    else:
        source.write_bytes(original.encode("utf-8"))
    manifest = ("[package]\nname = 'cpp2-mapped-context'\nversion = '0.1.0'\ncpp = 23\n"
                "[cppfront]\nmode = 'mixed'\n[native]\nkind = 'app'\nsources = ['src/main.cpp2']\n"
                "[native.common]\n"
                f"defines = ['CX_TEST_MAPPED_TYPE={macro}']\n"
                "[analyzer]\nenabled = true\nsemantic = true\nlowir = false\n"
                "compile-device = 'cpu'\n"
                f"compiler = {json.dumps(str(cxc))}\n")
    (root / "cx.toml").write_text(manifest, encoding="utf-8")
    evidence = root / f"producer-{macro}"
    evidence.mkdir(exist_ok=True)
    (evidence / "manifest.toml").write_text(manifest, encoding="utf-8")
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(cxc)
    completed = subprocess.run([str(cx), "check", "--json", "--offline", "-j1"],
                               cwd=root, env=env, capture_output=True, timeout=300)
    (evidence / "cx-check.stdout.json").write_bytes(completed.stdout)
    (evidence / "cx-check.stderr.txt").write_bytes(completed.stderr)
    assert completed.returncode == 0, (macro, completed.stderr[-3000:])
    summary = json.loads(completed.stdout)
    assert summary["ok"] is True
    abs_path = lambda value: (root / value).resolve()
    path = abs_path(summary["compileFactsFile"])
    raw_collection = path.read_bytes()
    (evidence / "compile_facts.json").write_bytes(raw_collection)
    collection = json.loads(raw_collection)
    assert collection["format"] == "cx-compile-facts/1"
    units = [unit for unit in collection["units"] if abs_path(unit["source"]) == source
             and unit.get("language") == "cpp2"]
    assert len(units) == 1
    unit = units[0]
    assert unit["status"] == "collected"
    assert any(arg == "-DCX_TEST_MAPPED_TYPE=" + macro for arg in unit["arguments"]), unit["arguments"]
    generated = abs_path(unit["generatedSource"])
    assert abs_path(unit["compilerSource"]) == generated
    generated_text = generated.read_bytes().decode("utf-8")
    assert unit["sourceText"] == generated_text
    front = unit["frontend"]
    assert front["sourceMapFormat"] == "cx.cpp2.lines/1"
    selected = [item for item in front["inputs"] if abs_path(item["source"]) == source
                and abs_path(item["generated"]) == generated]
    assert len(selected) == 1
    map_file = abs_path(selected[0]["sourceMap"])
    assert abs_path(unit["sourceMap"]) == map_file
    map_text = map_file.read_bytes().decode("utf-8")
    roles = {item["role"]: item for item in unit["inputMaterials"]
             if item.get("role") in ("original-Cpp2-input", "cpp2-source-line-map")}
    assert roles["original-Cpp2-input"]["state"] == "file"
    assert roles["original-Cpp2-input"]["text"] == original
    assert abs_path(roles["original-Cpp2-input"]["path"]) == source
    assert roles["cpp2-source-line-map"]["state"] == "file"
    assert roles["cpp2-source-line-map"]["text"] == map_text
    assert abs_path(roles["cpp2-source-line-map"]["path"]) == map_file
    semantic = unit["semantic"]
    assert semantic["status"] == "collected" and semantic["sourceText"] == generated_text
    report = semantic["report"]
    assert report["format"] == "cxc.editor-facts.v1"
    types = {row["id"]: row for row in report["types"]}
    entities = {row["id"]: row for row in report["entities"]}
    expected = {
        "decl": ("int" if macro == "int" else "long int", None, None),
        "use": ("int" if macro == "int" else "long int",
                "int" if macro == "int" else "long int", "long int"),
        "independent": ("int", None, None),
    }
    observed = {}
    encoded = generated_text.encode("utf-8")
    line_map = [tuple(map(int, line.split())) for line in map_text.splitlines()]
    for row in report["observations"]:
        if row.get("extent") != "byte-range" or row.get("entity") not in entities:
            continue
        name = entities[row["entity"]]["name"]
        if name not in ("total", "independent"):
            continue
        role = "use" if name == "total" and row["kind"] == "expression" else (
            "decl" if name == "total" else "independent")
        assert role not in observed, row
        raw = row["range"]
        assert abs_path(raw["file"]) == generated
        prefix = encoded[:raw["beginByte"]].decode("utf-8")
        assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == name
        actual = tuple(types[row[field]]["spelling"] if row.get(field) is not None else None
                       for field in ("declared", "computed", "expected"))
        assert actual == expected[role], (macro, role, actual)
        at = original.rindex(name) if role == "use" else original.index(name)
        orig_range = {"start": point(original, at), "end": point(original, at + len(name))}
        gen_range = {"start": point(generated_text, len(prefix)),
                     "end": point(generated_text, len(prefix) + len(name))}
        assert (gen_range["start"]["line"] + 1, orig_range["start"]["line"] + 1) in line_map
        observed[role] = {"original": orig_range, "generated": gen_range, "spelling": actual,
                          "owners": tuple((report["unit"], types[row[field]])
                                          if row.get(field) is not None else None
                                          for field in ("declared", "computed", "expected"))}
    assert set(observed) == set(expected)
    return source, original, generated, generated_text, map_text, unit, observed


def exercise(executable, root, evidence, left, right, native_tsp):
    source, original, generated, generated_text, map_text, a, observed_a = left
    other_source, other_original, other_generated, other_generated_text, other_map, b, observed_b = right
    assert (source, original, generated, generated_text, map_text) == (
        other_source, other_original, other_generated, other_generated_text, other_map)
    assert observed_a["use"]["owners"][2] == observed_b["use"]["owners"][2]
    assert observed_a["independent"]["owners"][0] == observed_b["independent"]["owners"][0]
    for key in observed_a:
        assert observed_a[key]["original"] == observed_b[key]["original"]
        assert observed_a[key]["generated"] == observed_b[key]["generated"]
    orig_uri, gen_uri = source.as_uri(), generated.as_uri()
    docs = {orig_uri: {"text": original, "version": 7},
            gen_uri: {"text": generated_text, "version": 8}}
    evidence.mkdir(parents=True, exist_ok=True)
    client = InstrumentedClient(executable, root, evidence / "protocol.jsonl")
    imports, snapshots, reverse_queries, type_queries = [], [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        client.send("initialized", {})
        for uri, data, language in ((orig_uri, docs[orig_uri], "cpp2"),
                                    (gen_uri, docs[gen_uri], "cpp")):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "languageId": language, **data}})

        def material(units, bindings=docs, error=None):
            current = client.request("typeServer/getSnapshot")
            # Actual units from two independently executed CX producer
            # contexts, unchanged except explicitly labeled stale control.
            request = {"snapshot": current, "directory": str(root), "documents": bindings,
                       "report": {"format": "cx-compile-facts/1", "units": units}}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > current
                return reply["snapshot"]

        def snapshot(uri, version, target, current):
            request = {"snapshot": current, "textDocument": {"uri": uri, "version": version},
                       "range": target}
            reply = client.request("cx/typeSnapshot", request)
            snapshots.append((request, reply))
            return reply

        def reverse(key, current):
            request = {"snapshot": current, "textDocument": {"uri": orig_uri, "version": 7},
                       "range": observed_a[key]["original"]}
            reply = client.request("cx/cpp2GeneratedLocations", request)
            reverse_queries.append((request, reply))
            assert reply["status"] == "current" and reply["locations"] == [{
                "uri": gen_uri, "range": observed_a[key]["generated"]}], reply
            assert reply["inferredBetweenEndpoints"] is False

        def type_query(field, current, expected_error=None):
            method = "typeServer/get" + field[0].upper() + field[1:]
            request = {"snapshot": current, "arg": {"uri": orig_uri, "range": observed_a["use"]["original"]}}
            reply = client.request(method, request, expected_error=expected_error)
            type_queries.append((method, request, expected_error if expected_error is not None else reply))
            return reply

        def check(current, context, conflict=False):
            for key, observation in context.items():
                reverse(key, current)
                original_query = native_tsp
                result = snapshot(orig_uri if original_query else gen_uri, 7 if original_query else 8,
                                  observation["original"] if original_query else observation["generated"], current)
                affected = (["declaredType"] if key == "decl" else ["declaredType", "computedType"] if key == "use" else []) if conflict else []
                assert result["status"] == ("typeAmbiguous" if affected else "ok")
                assert result.get("ambiguousTypes", []) == affected
                for role, spelling in zip(ROLES, observation["spelling"]):
                    if spelling is None or role in affected:
                        assert result[role] is None, result
                    else:
                        assert result[role]["kind"] == "cx.native-type/1"
                        assert result[role]["spelling"] == spelling
                        if original_query:
                            assert result[role]["sourceMapping"] == {
                                "kind": "exact", "originalUri": orig_uri, "generatedUri": gen_uri,
                                "originalRange": observation["original"], "generatedRange": observation["generated"],
                                "snapshot": current}
            if native_tsp:
                if conflict:
                    type_query("declaredType", current, -32802)
                    type_query("computedType", current, -32802)
                else:
                    assert type_query("declaredType", current)["spelling"] == context["use"]["spelling"][0]
                    assert type_query("computedType", current)["spelling"] == context["use"]["spelling"][1]
                assert type_query("expectedType", current)["spelling"] == "long int"

        check(material([a]), observed_a)
        check(material([b]), observed_b)
        check(material([a, a]), observed_a)
        check(material([a, b, a]), observed_a, conflict=True)
        check(material([b, a, b]), observed_b, conflict=True)
        old = deepcopy(b)
        # Genuine producer units record the physical compiler source both
        # as sourceText and among observed input materials. Keep this stale
        # test-local context consistent across all of those bindings.
        old["sourceText"] = "obsolete generated content"
        old["semantic"]["sourceText"] = old["sourceText"]
        for item in old["inputMaterials"]:
            if (root / item["path"]).resolve() == generated:
                item["text"] = old["sourceText"]
        current = material([a, old])
        check(current, observed_a)
        stale = deepcopy(docs)
        stale[orig_uri]["text"] = "obsolete original binding"
        material([a], stale, error=-32802)
        check(current, observed_a)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(snapshots, "cx/typeSnapshot")
        client.assert_trace(reverse_queries, "cx/cpp2GeneratedLocations")
        for method in ("typeServer/getDeclaredType", "typeServer/getComputedType", "typeServer/getExpectedType"):
            client.assert_trace([(request, reply) for selected, request, reply in type_queries
                                 if selected == method], method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--cxtsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    project = root / "project"
    left = produce(args.cx.resolve(), args.cxc.resolve(), project, "int")
    right = produce(args.cx.resolve(), args.cxc.resolve(), project, "long")
    exercise(args.cxlsp.resolve(), project, root / "cxlsp", left, right, False)
    exercise(args.cxtsp.resolve(), project, root / "cxtsp", left, right, True)
    print("Actual CX/CXC mapped conflicting type role and standalone traces PASS")


if __name__ == "__main__":
    main()
