# SPDX-License-Identifier: Apache-2.0
"""Real native LowIR call graph paths consumed by the host CxAnalyzer."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """int leaf(int n) { return n + 1; }
int middle(int n) { return leaf(n); }
int entry(int n) { return middle(n); }
int disconnected(int n) { return n; }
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
    source = root / "call-graph.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "compile-facts.json"
    run([args.cxc.resolve(), "--backend=native", "--compile-device=cpu",
         "-std=c++29", "-fsyntax-only", "--emit-compile-facts="+str(facts), source])
    report = json.loads(facts.read_bytes())
    assert report["factsSchema"] == "cxc.lowir-facts.v1"
    symbols = {row["name"]: row["symbol"] for row in report["functions"]}
    assert set(symbols) >= {"leaf", "middle", "entry", "disconnected"}, symbols
    calls = report["interproceduralEffects"]["calls"]
    expected_pairs = [(symbols["entry"], symbols["middle"]), (symbols["middle"], symbols["leaf"])]
    direct_edges = []
    for caller, callee in expected_pairs:
        edges = [edge for edge in calls if edge.get("caller") == caller and edge.get("callee") == callee]
        assert len(edges) == 1 and edges[0]["targetKind"] == "defined-function", calls
        graph_edges = [edge for edge in report["callGraph"]["edges"]
                       if edge.get("caller") == caller and edge.get("callee") == callee]
        assert len(graph_edges) == 1 and graph_edges[0]["instruction"] == edges[0]["instruction"]
        direct_edges.append(graph_edges[0])
    request = {"format": "cx-analyzer-request/1", "snapshot": 2,
        "documents": [{"source": str(source), "text": SOURCE, "version": 1}],
        "reports": [{"material": "actual-native-call-graph", "report": report}],
        "query": {"kind": "callGraph", "symbol": symbols["entry"], "targetSymbol": symbols["leaf"], "maxDepth": 8, "snapshot": 2}}
    reqfile = root / "request.json"
    def query(name):
        reqfile.write_text(json.dumps(request), encoding="utf-8")
        data = run([args.cxanalyzer.resolve(), "query", "--from", reqfile, "--root", root, "--json"])
        (root / (name+".json")).write_bytes(data)
        return json.loads(data)
    result = query("found")
    assert result["edgeSource"] == "callGraph"
    assert result["path"]["status"] == "found" and result["path"]["edges"] == direct_edges, result
    request["query"]["maxDepth"] = 1
    bounded = query("bounded")
    assert bounded["path"]["status"] == "unknown" and not bounded["path"]["edges"], bounded
    request["query"].update(maxDepth=8, targetSymbol=symbols["disconnected"])
    disconnected = query("disconnected")
    assert disconnected["path"]["status"] == "not-reachable-in-reported-edges" and not disconnected["path"]["edges"], disconnected
    print("actual LowIR call path:", expected_pairs, "depth bound and disconnected scope checked")

if __name__ == "__main__":
    main()
