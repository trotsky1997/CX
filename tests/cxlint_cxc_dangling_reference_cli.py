# SPDX-License-Identifier: Apache-2.0
"""Real native direct returned-reference observations, never executed."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """int& direct_local() { int local = 7; return local; }
int global = 5;
int& static_local() { static int kept = 8; return kept; }
int& global_ref() { return global; }
int& alias_ref(int& external) { int& alias = external; return alias; }
int by_value() { int copied = 9; return copied; }
"""

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxlint", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "reference-return.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "editor-facts.json"
    native = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", str(source)],
        capture_output=True, timeout=30)
    assert native.returncode == 0, native.stderr.decode()
    facts.write_bytes(native.stdout)
    report = json.loads(native.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected = SOURCE.index("return local;") + len("return ")
    rows = []
    for row in report["observations"]:
        if "danglingReferenceReturn" not in row:
            continue
        fact = row["danglingReferenceReturn"]
        assert Path(row["file"]).resolve() == source
        assert fact["returnsReference"] and fact["refersToLocalStorage"] and fact["storageDiesAtReturn"]
        assert fact["objectName"] == "local"
        offset = sum(len(line.encode("utf-8")) for line in SOURCE.splitlines(keepends=True)[:row["line"]-1]) + row["column"]-1
        rows.append(offset)
    assert rows == [expected], rows
    checked = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks",
        "cx.dangling-reference-return", "--typed-facts", str(facts),
        "--typed-facts-format", "cxc", str(source)], capture_output=True, timeout=30)
    assert checked.returncode == 1, checked.stderr.decode() + checked.stdout.decode()
    result = json.loads(checked.stdout)
    (root / "lint-result.json").write_bytes(checked.stdout)
    assert not result["diagnostics"], result
    findings = result["findings"]
    assert len(findings) == 1, findings
    finding = findings[0]
    assert finding["offset"] == expected and finding["length"] == 0
    assert finding["rule"] == "cx.dangling-reference-return" and finding["severity"] == "error"
    assert finding["message"] == "returning a reference to local 'local'" and "edit" not in finding
    print("actual direct local return point:", expected, "CXLINT exit:", checked.returncode)

if __name__ == "__main__":
    main()
