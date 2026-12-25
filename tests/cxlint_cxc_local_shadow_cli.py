# SPDX-License-Identifier: Apache-2.0
"""Actual native declaration identity shadowing facts through CXLINT."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """int nested() {
    int value = 1;
    { int value = 2; return value; }
}
int independent() { int value = 3; return value; }
int siblings() {
    { int local = 4; }
    { int local = 5; return local; }
}
"""

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxlint", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "shadow.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "editor-facts.json"
    compiled = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", str(source)],
        capture_output=True, timeout=30)
    assert compiled.returncode == 0, compiled.stderr.decode()
    facts.write_bytes(compiled.stdout)
    report = json.loads(compiled.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected = SOURCE.index("value = 2")
    observations = []
    for row in report["observations"]:
        if not row.get("localShadow"):
            continue
        shadow = row["localShadow"]
        assert Path(row["file"]).resolve() == source and row["kind"] == "declaration"
        assert shadow["name"] == shadow["hiddenDeclaration"] == "value"
        assert shadow["nestedScope"] and not shadow["sameScope"] and shadow["distinctSemanticIdentity"]
        offset = sum(len(line.encode("utf-8")) for line in SOURCE.splitlines(keepends=True)[:row["line"]-1]) + row["column"]-1
        observations.append(offset)
    assert observations == [expected], observations
    checked = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks",
        "cx.local-shadow", "--typed-facts", str(facts), "--typed-facts-format", "cxc", str(source)],
        capture_output=True, timeout=30)
    assert checked.returncode == 0, checked.stderr.decode()
    result = json.loads(checked.stdout)
    (root / "lint-result.json").write_bytes(checked.stdout)
    assert not result["diagnostics"], result
    findings = result["findings"]
    assert len(findings) == 1, findings
    finding = findings[0]
    assert finding["rule"] == "cx.local-shadow" and finding["offset"] == expected and finding["length"] == 0
    assert finding["message"] == "local 'value' shadows 'value'" and "edit" not in finding
    print("actual nested shadow point:", expected, "CXLINT exit:", checked.returncode)

if __name__ == "__main__":
    main()
