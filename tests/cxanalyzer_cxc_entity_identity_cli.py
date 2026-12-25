# SPDX-License-Identifier: Apache-2.0
"""Real native same-name entity identities in an Analyzer report-local query."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """int first() { int value = 7; return value; }
double second() { double value = 2.5; return value; }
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
    source = root / "identities.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    raw = run([args.cxc.resolve(), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
               "-std=c++29", source])
    (root / "editor-facts.json").write_bytes(raw)
    report = json.loads(raw)
    assert report["format"] == "cxc.editor-facts.v1"
    entities = {row["id"]: row for row in report["entities"] if row.get("name") == "value"}
    assert len(entities) == 2, entities
    types = {row["id"]: row for row in report["types"]}
    declared = {row["entity"]: row["declared"] for row in report["observations"]
                if row.get("entity") in entities and row.get("kind") == "declaration"}
    assert set(declared) == set(entities) and {types[i]["spelling"] for i in declared.values()} == {"int", "double"}
    request = {"format": "cx-analyzer-request/1", "snapshot": 2,
        "documents": [{"source": str(source), "text": SOURCE, "version": 1}],
        "reports": [{"material": "actual-native-entities", "report": report}],
        "query": {"kind": "entities", "name": "value", "snapshot": 2}}
    reqfile = root / "request.json"
    def query(name):
        reqfile.write_text(json.dumps(request), encoding="utf-8")
        data = run([args.cxanalyzer.resolve(), "query", "--from", reqfile, "--root", root, "--json"])
        (root / (name+".json")).write_bytes(data)
        return json.loads(data)
    result = query("ambiguous")
    assert result["status"] == "ambiguous" and result["ambiguous"], result
    assert len(result["matches"]) == 2
    for entry in result["matches"]:
        identity = entry["record"]["id"]
        assert entry["record"] == entities[identity]
        for field in ("occurrences", "observations"):
            expected = [row for row in report.get(field, []) if row.get("entity", row.get("entityId")) == identity]
            assert [attached["record"] for attached in entry[field]] == expected, entry
        assert entry["observations"]
        assert any(ref["field"] == "declared" and ref["record"] == types[declared[identity]]
                   for attached in entry["observations"] for ref in attached["typeReferences"]), entry
        request["query"] = {"kind": "entities", "entityId": identity, "snapshot": 2}
        exact = query("entity-" + str(identity))
        assert exact["status"] == "available" and not exact["ambiguous"] and exact["matches"] == [entry]
    request["query"] = {"kind": "entities", "name": "unbound_name", "snapshot": 2}
    absent = query("missing")
    assert absent["status"] == "not-found" and not absent["matches"], absent
    print("actual same-name compiler entities:", sorted(entities), "ambiguity/exact-ID/missing gated")

if __name__ == "__main__":
    main()
