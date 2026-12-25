#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual full SDK normal-check Cpp2 artifact and explicit editor refresh routes."""
import argparse
import json
import os
from pathlib import Path
import subprocess

from cxlsp_cxc_aggregate_cpp2_maps_cli import produce
from editor_call_context_occurrences_cli import InstrumentedClient


def exercise(executable, root, evidence, product, native_tsp):
    source, text, generated, generated_text, original_range, generated_range, collection, index = product
    unit = collection["units"][index]
    map_file = (root / unit["sourceMap"]).resolve()
    original_map = map_file.read_bytes()
    evidence.mkdir(parents=True, exist_ok=True)
    orig_uri, gen_uri = source.as_uri(), generated.as_uri()
    client = InstrumentedClient(executable, root, evidence / "rpc.jsonl")
    records = {}

    def request(method, params, error=None):
        reply = client.request(method, params, expected_error=error)
        records.setdefault(method, []).append((params, error if error is not None else reply))
        return reply

    def current():
        return client.request("typeServer/getSnapshot")

    def project(method, refresh, version=7, error=None):
        before = current()
        reply = request(method, {"snapshot": before,
                         "textDocument": {"uri": orig_uri, "version": version}}, error)
        if error is None:
            assert reply["status"] == "accepted" and reply["compilerExecuted"] is refresh, reply
            assert reply["snapshot"] > before and reply["snapshot"] == current()
            return reply["snapshot"]

    def type_at(uri, version, extent, snapshot):
        return request("cx/typeSnapshot", {"snapshot": snapshot,
                       "textDocument": {"uri": uri, "version": version}, "range": extent})

    def check(snapshot, mapped):
        reply = request("cx/cpp2GeneratedLocations", {"snapshot": snapshot,
                        "textDocument": {"uri": orig_uri, "version": 7}, "range": original_range})
        assert reply["inferredBetweenEndpoints"] is False
        if mapped:
            assert reply["status"] == "current", reply
            assert reply["locations"] == [{"uri": gen_uri, "range": generated_range}], reply
        else:
            assert reply["status"] != "current" and not reply["locations"], reply
        physical = type_at(gen_uri, 8, generated_range, snapshot)
        assert physical["status"] == "ok" and physical["declaredType"]["spelling"] == "int", physical
        if native_tsp:
            original = type_at(orig_uri, 7, original_range, snapshot)
            if mapped:
                assert original["status"] == "ok" and original["declaredType"]["spelling"] == "int", original
                assert original["declaredType"]["sourceMapping"] == {
                    "kind": "exact", "generatedUri": gen_uri, "generatedRange": generated_range,
                    "originalUri": orig_uri, "originalRange": original_range, "snapshot": snapshot}
            else:
                assert original["declaredType"] is None, original

    try:
        request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        for u, language, v, content in ((orig_uri, "cpp2", 7, text), (gen_uri, "cpp", 8, generated_text)):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": u, "languageId": language, "version": v, "text": content}})
        stamp = collection["context"]
        selection = request("cx/selectProjectContext", {"source": gen_uri, "target": stamp["target"],
                            "configuration": stamp["profile"], "snapshot": current()})
        assert selection["selected"], selection
        # Load only the actual producer's persisted normal-check material.
        check(project("cx/loadProjectFacts", False), True)
        check(project("cx/refreshProjectFacts", True), True)
        # Physically change the owned map while leaving the old map in the
        # editor and generated source unchanged; then restore exact bytes.
        map_file.write_bytes(original_map + b"1 1\n")
        check(project("cx/refreshProjectFacts", True), False)
        map_file.write_bytes(original_map)
        check(project("cx/refreshProjectFacts", True), True)
        map_file.unlink()
        check(project("cx/refreshProjectFacts", True), False)
        map_file.write_bytes(original_map)
        check(project("cx/refreshProjectFacts", True), True)
        client.send("textDocument/didChange", {"textDocument": {"uri": orig_uri, "version": 9},
                    "contentChanges": [{"text": text + "\n"}]})
        project("cx/refreshProjectFacts", True, version=9, error=-32802)
        for method, pairs in records.items():
            client.assert_trace(pairs, method)
    finally:
        map_file.write_bytes(original_map)
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "cxc", "cxlsp", "cxtsp", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    project = root / "project"
    product = produce(args.cx.resolve(), args.cxc.resolve(), project)
    # Actual analyzer CLI refresh returns analysis, not a replacement
    # compile material collection. Verify execution and preserve output.
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(args.cxc.resolve())
    completed = subprocess.run([str(args.cx.resolve()), "analyzer", "analyze", "--project",
                                "--refresh", "--json"], cwd=project, env=env,
                               capture_output=True, timeout=300)
    (root / "analyzer-refresh.stdout.json").write_bytes(completed.stdout)
    (root / "analyzer-refresh.stderr.txt").write_bytes(completed.stderr)
    assert completed.returncode == 0, completed.stderr[-3000:]
    analysis = json.loads(completed.stdout)
    assert analysis["compilerExecuted"] is True and analysis["format"] == "cx-analyzer-project-report/1"
    exercise(args.cxlsp.resolve(), project, root / "cxlsp", product, False)
    exercise(args.cxtsp.resolve(), project, root / "cxtsp", product, True)
    print("Actual CX analyzer and CXLSP/CXTSP Cpp2 refresh material trace PASS")


if __name__ == "__main__":
    main()
