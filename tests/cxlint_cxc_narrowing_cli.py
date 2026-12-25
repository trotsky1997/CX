# SPDX-License-Identifier: Apache-2.0
"""Consume actual native CXC conversion observations with CXLINT."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """int to_int(double value) { return value; }
char to_char(int value) { return value; }
float to_float(double value) { return value; }
int wider(char value) { return value; }
double wider_float(float value) { return value; }
"""

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxlint", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "conversions.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "editor-facts.json"
    compiled = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", str(source)],
        capture_output=True, timeout=30)
    assert compiled.returncode == 0, compiled.stderr.decode()
    facts.write_bytes(compiled.stdout)
    report = json.loads(compiled.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected = {
        SOURCE.index("return value;", SOURCE.index("int to_int"))+7: "float-to-int-domain",
        SOURCE.index("return value;", SOURCE.index("char to_char"))+7: "integer-range-exclusion",
        SOURCE.index("return value;", SOURCE.index("float to_float"))+7: "float-width-reduction",
    }
    actual = {}
    lines = SOURCE.splitlines(keepends=True)
    types = {row["id"]: row["spelling"] for row in report["types"]}
    messages = {}
    for row in report["observations"]:
        conversion = row.get("conversion", {})
        if conversion.get("kind") not in expected.values():
            continue
        assert Path(row["file"]).resolve() == source
        offset = sum(len(line.encode("utf-8")) for line in lines[:row["line"]-1]) + row["column"]-1
        assert offset not in actual and SOURCE[offset:offset+5] == "value", row
        actual[offset] = conversion["kind"]
        messages[offset] = "conversion from " + types[row["computed"]] + " to " + types[conversion["destination"]] + " may change the value"
    assert actual == expected, actual
    checked = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks", "cx.narrowing-conversion",
        "--typed-facts", str(facts), "--typed-facts-format", "cxc", str(source)],
        capture_output=True, timeout=30)
    assert checked.returncode == 0, checked.stderr.decode()
    result = json.loads(checked.stdout)
    (root / "lint-result.json").write_bytes(checked.stdout)
    assert not result["diagnostics"], result
    findings = result["findings"]
    assert len(findings) == len(expected) and {f["offset"] for f in findings} == set(expected), findings
    assert all(f["rule"] == "cx.narrowing-conversion" and f["length"] == 0
               and f["message"] == messages[f["offset"]] and "edit" not in f for f in findings), findings
    print("actual narrowing conversion kinds:", actual, "CXLINT exit:", checked.returncode)

if __name__ == "__main__":
    main()
