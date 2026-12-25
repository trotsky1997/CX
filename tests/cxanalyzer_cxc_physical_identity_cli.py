# SPDX-License-Identifier: Apache-2.0
"""Observe real native primary/header ownership via normal Analyzer CLI."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    p = argparse.ArgumentParser()
    for key in ("cxc", "cxanalyzer", "directory"):
        p.add_argument("--" + key, type=Path, required=True)
    args = p.parse_args()
    root = args.directory.resolve(); root.mkdir(parents=True, exist_ok=True)
    source, header = root / "primary.cpp", root / "local.hpp"
    source.write_bytes('#include "local.hpp"\n/* 計 */ int primary_value(int n, double a) { return n; }\n#ifdef EXTRA_TYPE\nlong extra_sample(long v) { return v; }\n#endif\n'.encode())
    header.write_bytes('/* 入 */ double header_value = 1.5;\n'.encode())
    def run(argv):
        proc = subprocess.run(argv, cwd=root, capture_output=True, timeout=60)
        assert proc.returncode == 0, (proc.stderr, proc.stdout)
        return proc.stdout
    data = run([args.cxc.resolve(), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29", source])
    (root / "native-report.json").write_bytes(data)
    raw = json.loads(data)
    assert raw["format"] == "cxc.editor-facts.v1"
    docs = [{"source": str(f), "text": f.read_text(), "version": 3} for f in (source, header)]
    request = {"format": "cx-analyzer-request/1", "snapshot": 8, "documents": docs,
               "reports": [{"material": "fresh-native", "report": raw}]}
    types = {r["id"]:r for r in raw["types"]}
    with (root / "query-trace.jsonl").open("w", encoding="utf8") as trace:
        def query(params):
            envelope = dict(request, query=dict(params, snapshot=8))
            path = root / "request.json"; path.write_text(json.dumps(envelope))
            reply = json.loads(run([args.cxanalyzer.resolve(), "query", "--from", path, "--root", root, "--json"]))
            trace.write(json.dumps({"request": params, "response": reply}) + "\n")
            return reply
        for owner,name in ((source, "primary_value"), (header,"header_value")):
            entity, = [r for r in raw["entities"] if r.get("name") == name]
            row, = [r for r in raw["observations"] if r.get("kind") == "declaration" and r.get("entity") == entity["id"]]
            extent = row["range"]; start, end = extent["beginByte"], extent["endByte"]
            assert row["extent"] == "byte-range" and (root / extent["file"]).resolve() == owner
            assert owner.read_bytes()[start:end] == name.encode()
            base = {"kind":"typeContext","source":extent["file"],"typeId":row["declared"]}
            exact = query(dict(base, beginByte=start,endByte=end))
            observations = exact["observations"]
            assert any(e["observation"] == row and any(t.get("record") == types[row["declared"]] for t in e["types"]) for e in observations)
            for at in (start,start+1,end-1):
                assert query(dict(base,byteOffset=at))["observations"] == observations
            assert not any(e["observation"] == row for e in query(dict(base,byteOffset=end))["observations"])
            assert not query(dict(base,source=str(root/"foreign"),beginByte=start,endByte=end))["observations"]
            owning = {"kind":"type", "source":str(owner), "version":3}
            for at in (start, start+1, end-1):
                projection = query(dict(owning, offset=at))
                assert projection["typeCompatibilityInferred"] is False
                assert any(r.get("entity") == entity["id"] and r.get("offset") == start and
                           r.get("length") == end-start and r["rangeMeaning"] == "compiler-identifier-byte-range" and
                           r["declared"]["typeRecord"] == types[row["declared"]] and
                           r["provenance"]["materialId"] == exact["materialId"] for r in projection["observations"])
            assert not any(r.get("entity") == entity["id"] and r.get("offset")==start for
                           r in query(dict(owning,offset=end))["observations"])
            assert query(dict(owning,offset=start,version=4))["status"] == "stale"
            found = query({"kind":"entities","entityId":entity["id"]})
            match, = found["matches"]
            assert found["materialId"] == exact["materialId"] and match["record"] == entity
            for key in ("occurrences","observations"):
                expected = [r for r in raw.get(key,[]) if r.get("entity",r.get("entityId")) == entity["id"]]
                assert [r["record"] for r in match[key]] == expected
        # Exercise report-local function result/parameter edges via the public
        # CLI, then make a genuinely different second compilation context.
        function, = [t for t in types.values() if t.get("typeKindName") == "function" and len(t.get("parameters", [])) == 2]
        select = {"kind":"typeGraph","typeId":function["id"]}
        graph = query(select)
        assert graph["status"] == "available" and graph["unit"] == raw["unit"]
        node = graph["nodes"][0]
        assert node["record"] == function
        edges = {(e["field"], e.get("position")): e for e in node["edges"]}
        assert edges["element",None]["target"] == function["element"]
        for index, parameter in enumerate(function["parameters"]):
            assert edges["parameters",index]["target"] == parameter
            assert edges["parameters",index]["status"] == "resolved"
        assert all(types[n["id"]] == n["record"] for n in graph["nodes"])
        absent = query(dict(select,typeId=max(types)+1))
        assert absent["status"] == "unknown-root" and not absent["nodes"]
        secondary = run([args.cxc.resolve(), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                         "-std=c++29", "-DEXTRA_TYPE=1", source])
        (root / "native-extra-report.json").write_bytes(secondary)
        extra = json.loads(secondary)
        assert any(e.get("name") == "extra_sample" for e in extra["entities"])
        request["reports"].append({"material":"with-extra","report":extra})
        ambiguous = query(select)
        assert ambiguous["status"] == "ambiguous-material" and len(ambiguous["candidateMaterials"]) == 2
        assert query(dict(select,materialId=graph["materialId"]))["nodes"] == graph["nodes"]
        second_id, = set(ambiguous["candidateMaterials"]) - {graph["materialId"]}
        unique, = [t for t in extra["types"] if t.get("typeKindName") == "function" and len(t.get("parameters",[]))==1]
        selected = query(dict(select,materialId=second_id,typeId=unique["id"]))
        assert selected["nodes"][0]["record"] == unique and selected["materialId"] == second_id
    print("native physical-source and entity ownership: actual compiler and Analyzer CLI passed")

if __name__ == "__main__":
    main()
