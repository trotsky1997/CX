#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh actual CX compile-material producer and CXLSP/CXTSP Cpp2 mapping."""
import argparse
from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_semantic_partial_cli import point

FIXTURE = Path(__file__).parent / "cxc_aggregate_cpp2_map_fixture.cpp2"


def absolute(root, value):
    return (root / value).resolve()


def produce(cx, cxc, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "src" / "main.cpp2"
    source.parent.mkdir(parents=True, exist_ok=True)
    original = FIXTURE.read_bytes().decode("utf-8")
    source.write_bytes(original.encode("utf-8"))
    manifest = ("[package]\nname = 'cpp2-material-map'\nversion = '0.1.0'\ncpp = 23\n"
                "[cppfront]\nmode = 'mixed'\n"
                "[analyzer]\nenabled = true\nsemantic = true\nlowir = false\n"
                "compile-device = 'cpu'\n"
                f"compiler = {json.dumps(str(cxc))}\n")
    (root / "cx.toml").write_text(manifest, encoding="utf-8")
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(cxc)
    completed = subprocess.run([str(cx), "check", "--json", "--offline", "-j1"],
                               cwd=root, env=env, capture_output=True, timeout=300)
    (root / "cx-check.stdout.json").write_bytes(completed.stdout)
    (root / "cx-check.stderr.txt").write_bytes(completed.stderr)
    assert completed.returncode == 0, (completed.returncode, completed.stderr[-3000:])
    summary = json.loads(completed.stdout)
    assert summary["ok"] is True
    material_path = absolute(root, summary["compileFactsFile"])
    # Preserve the producer's own file as emitted; derive expectations from
    # its exact observed inputs rather than a hand-built mapping envelope.
    collection = json.loads(material_path.read_bytes())
    assert collection["format"] == "cx-compile-facts/1"
    indexes = [i for i, unit in enumerate(collection["units"])
               if absolute(root, unit["source"]) == source and unit.get("language") == "cpp2"]
    assert len(indexes) == 1, indexes
    index = indexes[0]
    unit = collection["units"][index]
    assert unit["status"] == "collected", unit
    generated = absolute(root, unit["compilerSource"])
    assert generated == absolute(root, unit["generatedSource"])
    generated_text = generated.read_bytes().decode("utf-8")
    assert unit["sourceText"] == generated_text
    frontend = unit["frontend"]
    assert frontend["sourceMapFormat"] == "cx.cpp2.lines/1"
    selected = [entry for entry in frontend["inputs"]
                if absolute(root, entry["source"]) == source and
                absolute(root, entry["generated"]) == generated]
    assert len(selected) == 1, selected
    map_file = absolute(root, selected[0]["sourceMap"])
    assert absolute(root, unit["sourceMap"]) == map_file and map_file.suffix == ".cxmap"
    map_text = map_file.read_bytes().decode("utf-8")
    rows = [tuple(map(int, line.split())) for line in map_text.splitlines()]
    assert rows and all(len(pair) == 2 and min(pair) > 0 for pair in rows)
    roles = {}
    for item in unit["inputMaterials"]:
        if item.get("role") in ("original-Cpp2-input", "cpp2-source-line-map"):
            assert item["state"] == "file" and item["role"] not in roles, item
            roles[item["role"]] = item
    assert absolute(root, roles["original-Cpp2-input"]["path"]) == source
    assert roles["original-Cpp2-input"]["text"] == original
    assert absolute(root, roles["cpp2-source-line-map"]["path"]) == map_file
    assert roles["cpp2-source-line-map"]["text"] == map_text
    semantic = unit["semantic"]
    assert semantic["status"] == "collected" and semantic["sourceText"] == generated_text
    report = semantic["report"]
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"]}
    types = {row["id"]: row for row in report["types"]}
    observations = [row for row in report["observations"]
                    if row.get("kind") == "declaration" and row.get("extent") == "byte-range"
                    and entities.get(row.get("entity"), {}).get("name") == "total"]
    assert len(observations) == 1, observations
    obs = observations[0]
    raw = obs["range"]
    assert absolute(root, raw["file"]) == generated
    assert types[obs["declared"]]["spelling"] == "int"
    encoded = generated_text.encode("utf-8")
    prefix = encoded[:raw["beginByte"]].decode("utf-8")
    assert encoded[raw["beginByte"]:raw["endByte"]].decode("utf-8") == "total"
    generated_range = {"start": point(generated_text, len(prefix)),
                       "end": point(generated_text, len(prefix) + 5)}
    start = original.index("total")
    original_range = {"start": point(original, start), "end": point(original, start + 5)}
    assert (generated_range["start"]["line"] + 1, original_range["start"]["line"] + 1) in rows
    return source, original, generated, generated_text, original_range, generated_range, collection, index


def exercise(executable, root, evidence, product, native_tsp):
    source, text, generated, generated_text, original_range, generated_range, collection, index = product
    evidence.mkdir(parents=True, exist_ok=True)
    orig_uri, gen_uri = source.as_uri(), generated.as_uri()
    bindings = {orig_uri: {"text": text, "version": 7},
                gen_uri: {"text": generated_text, "version": 8}}
    client = InstrumentedClient(executable, root, evidence / "protocol.jsonl")
    imports, reverses, snapshots = [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init)
        client.send("initialized", {})
        for uri, data, language in ((orig_uri, bindings[orig_uri], "cpp2"),
                                    (gen_uri, bindings[gen_uri], "cpp")):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "languageId": language, **data}})

        def material(report, documents=None, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": bindings if documents is None else documents, "report": report}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot
                return reply["snapshot"]

        def reverse(snapshot, expected_current, version=7):
            request = {"snapshot": snapshot, "textDocument": {"uri": orig_uri, "version": version},
                       "range": original_range}
            reply = client.request("cx/cpp2GeneratedLocations", request)
            reverses.append((request, reply))
            assert reply["inferredBetweenEndpoints"] is False
            if expected_current:
                assert reply["status"] == "current"
                assert reply["locations"] == [{"uri": gen_uri, "range": generated_range}], reply
            else:
                assert reply["status"] != "current" and not reply["locations"], reply

        def snapshot(uri, version, extent, current):
            request = {"snapshot": current, "textDocument": {"uri": uri, "version": version},
                       "range": extent}
            reply = client.request("cx/typeSnapshot", request)
            snapshots.append((request, reply))
            return reply

        def check(current, has_map):
            reverse(current, has_map)
            if has_map:
                direct = snapshot(gen_uri, 8, generated_range, current)
                assert direct["status"] == "ok" and direct["declaredType"]["spelling"] == "int"
            if native_tsp:
                mapped = snapshot(orig_uri, 7, original_range, current)
                if has_map:
                    assert mapped["status"] == "ok" and mapped["declaredType"]["spelling"] == "int"
                    assert mapped["declaredType"]["sourceMapping"] == {
                        "kind": "exact", "generatedUri": gen_uri, "generatedRange": generated_range,
                        "originalUri": orig_uri, "originalRange": original_range, "snapshot": current}
                else:
                    assert mapped["declaredType"] is None, mapped

        current = material(collection)
        check(current, True)
        duplicate = deepcopy(collection)
        duplicate["units"].append(deepcopy(duplicate["units"][index]))
        check(material(duplicate), True)

        # Test-local omission/staleness controls only; the original producer
        # artifact is untouched and the actual .cxmap remains on disk.
        for mode in ("missing_map", "stale_original", "malformed_map", "stale_generated"):
            control = deepcopy(collection)
            row = control["units"][index]
            if mode == "missing_map":
                row["inputMaterials"] = [item for item in row["inputMaterials"]
                                         if item.get("role") != "cpp2-source-line-map"]
            elif mode == "stale_generated":
                row["sourceText"] = "obsolete generated bytes"
            else:
                role = "original-Cpp2-input" if mode == "stale_original" else "cpp2-source-line-map"
                item = next(item for item in row["inputMaterials"] if item.get("role") == role)
                item["text"] = "obsolete original" if mode == "stale_original" else "1 1 trailing"
            check(material(control), False)

        current = material(collection)
        check(current, True)
        stale = deepcopy(bindings)
        stale[orig_uri]["text"] = "obsolete binding"
        material(collection, stale, error=-32802)
        check(current, True)
        client.send("textDocument/didChange", {"textDocument": {"uri": orig_uri, "version": 9},
                    "contentChanges": [{"text": text + "// edited\n"}]})
        newest = client.request("typeServer/getSnapshot")
        reverse(newest, False, version=9)
        if native_tsp:
            assert snapshot(orig_uri, 7, original_range, current)["status"] == "staleSnapshot"
        material(collection, error=-32802)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(reverses, "cx/cpp2GeneratedLocations")
        client.assert_trace(snapshots, "cx/typeSnapshot")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True,
                        help="CXC driver belonging to complete installed SDK")
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--cxtsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    project = root / "project"
    product = produce(args.cx.resolve(), args.cxc.resolve(), project)
    exercise(args.cxlsp.resolve(), project, root / "cxlsp", product, False)
    exercise(args.cxtsp.resolve(), project, root / "cxtsp", product, True)
    print("Actual CX compile material Cpp2 producer and CXLSP/CXTSP map trace PASS")


if __name__ == "__main__":
    main()
