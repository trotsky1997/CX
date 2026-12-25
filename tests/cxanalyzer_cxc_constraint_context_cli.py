# SPDX-License-Identifier: Apache-2.0
"""Actual native constrained template context, without invented satisfaction."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """template<class T> requires (sizeof(T) > 0)
T identity(T value) { return value; }
int caller() { return identity(7); }
// no constrained entity here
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
    source = root / "constraints.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    raw = run([args.cxc.resolve(), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
               "-std=c++29", source])
    (root / "editor-facts.json").write_bytes(raw)
    report = json.loads(raw)
    assert report["format"] == "cxc.editor-facts.v1"
    candidates = [row for row in report["observations"]
                  if row.get("constraintContext", {}).get("templateHeadKnown")
                  and row["constraintContext"].get("parameterCount") == 1
                  and row.get("line") == 3]
    assert candidates, report["observations"]
    row = candidates[0]
    original = row["constraintContext"]
    assert original["predicateKnown"] is False
    assert Path(row["file"]).resolve() == source
    assert original["parameters"][0]["kind"] == "type"
    if row.get("extent") == "byte-range":
        offset = row["range"]["beginByte"]
    else:
        offset = sum(len(line.encode("utf-8")) for line in SOURCE.splitlines(keepends=True)[:row["line"]-1]) + row["column"]-1
    request = {"format": "cx-analyzer-request/1", "snapshot": 4,
        "documents": [{"source": str(source), "text": SOURCE, "version": 1}],
        "reports": [{"material": "actual-native-constraints", "report": report}],
        "query": {"kind": "constraint", "source": str(source), "offset": offset,
                  "version": 1, "snapshot": 4}}
    reqfile = root / "request.json"
    def query(name):
        reqfile.write_text(json.dumps(request), encoding="utf-8")
        data = run([args.cxanalyzer.resolve(), "query", "--from", reqfile, "--root", root, "--json"])
        (root / (name+".json")).write_bytes(data)
        return json.loads(data)
    actual = query("constraint")
    assert actual["status"] in ("available", "multiple-observations")
    matches = [o for o in actual["observations"] if o.get("provenance", {}).get("material") == "actual-native-constraints"
               and all(o.get("constraintContext", {}).get(k) == v for k, v in original.items())]
    assert matches, actual
    assert matches[0]["constraintContext"]["satisfiability"] == "unavailable"
    assert actual["typeCompatibilityInferred"] is False
    request["query"]["offset"] = SOURCE.index("// no constrained")
    absent = query("absent")
    assert absent["status"] == "unknown" and not absent["observations"]
    request["query"].update(offset=offset, version=2)
    assert query("stale")["status"] == "stale"
    request["query"] = {"kind":"constraintContext", "snapshot":4}
    material = query("material-constraint")
    identity = matches[0]["provenance"]["materialId"]
    assert material["counts"]["constraintsReturned"] == len(material["constraints"])
    assert material["counts"]["overloadsReturned"] == len(material["overloads"])
    assert material["materialId"] == identity
    records = [c for c in material["constraints"] if c.get("line") == row["line"] and
               c["constraintContext"].get("parameterCount") == original["parameterCount"]]
    assert records, material
    for c in records:
        cc = c["constraintContext"]
        assert c["materialId"] == cc["materialId"] == identity
        assert cc["predicateKnown"] is False and cc["satisfiability"] == "unavailable"
        assert cc["satisfiabilityInferred"] is False and cc["reportUnit"] == report["unit"]
        if row.get("extent") == "byte-range":
            assert any(r.get("range") == row["range"] for r in records)
    for ov in material["overloads"]:
        assert ov["materialId"] == identity
        for candidate in ov.get("candidates",[]):
            assert candidate["materialId"] == identity
    print("actual native constraint context:", offset, "type parameter, predicate unknown, satisfiability unavailable")

if __name__ == "__main__":
    main()
