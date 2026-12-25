# SPDX-License-Identifier: Apache-2.0
"""Native CXC callContext through the real CxAnalyzer query command."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """long transform(int lhs, double rhs) { return lhs; }
long caller() { return transform(1, 2.0); }
// no call here
"""

def run(command):
    result = subprocess.run([str(item) for item in command], capture_output=True, timeout=30)
    assert result.returncode == 0, result.stderr.decode() + result.stdout.decode()
    return result.stdout

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxanalyzer", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "call.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    raw = run([args.cxc.resolve(), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
               "-std=c++29", source])
    (root / "editor-facts.json").write_bytes(raw)
    report = json.loads(raw)
    assert report["format"] == "cxc.editor-facts.v1"
    types = {row["id"]: row for row in report["types"]}
    call_rows = [row for row in report["observations"] if row.get("line") == 2 and
                 row.get("callContext", {}).get("arityKnown") and
                 len(row["callContext"]["parameters"]) == 2]
    assert len(call_rows) == 1, call_rows
    row = call_rows[0]
    call = row["callContext"]
    assert Path(row["file"]).resolve() == source and not call["variadic"]
    assert [parameter["position"] for parameter in call["parameters"]] == [0, 1]
    assert types[call["returnType"]]["spelling"] == "long int"
    assert [types[parameter["type"]]["spelling"] for parameter in call["parameters"]] == ["int", "double"]
    offset = sum(len(line.encode("utf-8")) for line in SOURCE.splitlines(keepends=True)[:row["line"]-1]) + row["column"]-1
    request = {"format": "cx-analyzer-request/1", "snapshot": 4,
        "documents": [{"source": str(source), "text": SOURCE, "version": 1}],
        "reports": [{"material": "actual-native-call", "report": report}],
        "query": {"kind": "call", "source": str(source), "offset": offset,
                  "version": 1, "snapshot": 4}}
    reqfile = root / "request.json"
    def query(name):
        reqfile.write_text(json.dumps(request), encoding="utf-8")
        result = run([args.cxanalyzer.resolve(), "query", "--from", reqfile, "--root", root, "--json"])
        (root / (name+".json")).write_bytes(result)
        return json.loads(result)
    actual = query("actual-call")
    assert actual["status"] in ("available", "multiple-observations") and actual["typeCompatibilityInferred"] is False
    matches = [o for o in actual["observations"]
               if o.get("provenance", {}).get("material") == "actual-native-call" and
               o.get("callContext", {}).get("returnType", {}).get("reportTypeId") == call["returnType"]]
    assert matches, actual
    result = matches[0]["callContext"]
    assert result["arityKnown"] and not result["variadic"]
    assert result["returnType"]["spelling"] == types[call["returnType"]]["spelling"]
    for expected, actual_parameter in zip(call["parameters"], result["parameters"]):
        assert actual_parameter["position"] == expected["position"]
        assert actual_parameter["type"]["reportTypeId"] == expected["type"]
        assert actual_parameter["type"]["spelling"] == types[expected["type"]]["spelling"]
    assert len(result["parameters"]) == 2
    request["query"]["offset"] = SOURCE.index("// no call")
    absent = query("absent-call")
    assert absent["status"] == "unknown" and not absent["observations"], absent
    request["query"].update(offset=offset, version=2)
    assert query("stale-call")["status"] == "stale"
    print("actual native call context:", offset, result["returnType"]["spelling"],
          [p["type"]["spelling"] for p in result["parameters"]], "unknown/stale gated")

if __name__ == "__main__":
    main()
