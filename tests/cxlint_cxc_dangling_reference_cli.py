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
    cxc, cxlint = args.cxc.resolve(), args.cxlint.resolve()
    # P2266: an eligible bare automatic local is an xvalue in C++23+.
    # The original C++29 source must be rejected, not passed on as facts.
    bare = root / "invalid-cpp29.cpp"; bare.write_text(SOURCE, encoding="utf-8")
    invalid = subprocess.run([cxc, "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", bare], capture_output=True, timeout=30)
    (root / "invalid-cpp29.stderr").write_bytes(invalid.stderr)
    assert invalid.returncode != 0 and b"invalid implicit conversion" in invalid.stderr, invalid
    assert not invalid.stdout.strip()
    for label, standard, text in (("cpp20-bare", "20", SOURCE), ("cpp29-volatile","29",
            SOURCE.replace("int& direct_local() { int local", "volatile int& direct_local() { volatile int local"))):
        out = root / label; out.mkdir(exist_ok=True)
        check(cxc, cxlint, out, standard, text)


def check(cxc, cxlint, root, standard, text):
    source = root / "reference-return.cpp"
    source.write_text(text, encoding="utf-8")
    facts = root / "editor-facts.json"
    native = subprocess.run([str(cxc), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++" + standard, str(source)],
        capture_output=True, timeout=30)
    assert native.returncode == 0, native.stderr.decode()
    facts.write_bytes(native.stdout)
    report = json.loads(native.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected = text.index("return local;") + len("return ")
    rows = []
    for row in report["observations"]:
        if "danglingReferenceReturn" not in row:
            continue
        fact = row["danglingReferenceReturn"]
        assert Path(row["file"]).resolve() == source
        assert fact["returnsReference"] and fact["refersToLocalStorage"] and fact["storageDiesAtReturn"]
        assert fact["objectName"] == "local"
        offset = sum(len(line.encode("utf-8")) for line in text.splitlines(keepends=True)[:row["line"]-1]) + row["column"]-1
        rows.append(offset)
    assert rows == [expected], rows
    checked = subprocess.run([str(cxlint), "--json", "--checks",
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
