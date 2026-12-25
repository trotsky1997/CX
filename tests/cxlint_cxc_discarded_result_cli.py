# SPDX-License-Identifier: Apache-2.0
"""Actual CXC selected-callee contracts through two existing CXLINT rules."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """[[nodiscard("keep result")]] int required() { return 7; }
int ordinary() { return 9; }
void no_result() {}
int caller() {
    required();
    ordinary();
    no_result();
    (void)required();
    int kept = required();
    return ordinary() + kept;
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
    source = root / "discarded.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "editor-facts.json"
    compile_result = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", str(source)],
        capture_output=True, timeout=30)
    assert compile_result.returncode == 0, compile_result.stderr.decode()
    facts.write_bytes(compile_result.stdout)
    report = json.loads(compile_result.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected_nodiscard = SOURCE.index("required();", SOURCE.index("int caller"))
    expected_plain = SOURCE.index("ordinary();", SOURCE.index("int caller"))
    actual = {}
    lines = SOURCE.splitlines(keepends=True)
    for row in report["observations"]:
        discarded = row.get("ignoredResult")
        if not discarded:
            continue
        assert Path(row["file"]).resolve() == source
        assert discarded["standaloneExpressionStatement"] and discarded["nonvoid"]
        offset = sum(len(line.encode("utf-8")) for line in lines[:row["line"]-1]) + row["column"]-1
        assert offset not in actual
        actual[offset] = discarded
    assert set(actual) == {expected_nodiscard, expected_plain}, actual
    assert actual[expected_nodiscard]["nodiscard"] and actual[expected_nodiscard]["reason"] == "keep result"
    assert not actual[expected_plain]["nodiscard"]
    checked = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks",
        "CXLINT_NODISCARD_CONTRACT,cx.ignored-result", "--typed-facts", str(facts),
        "--typed-facts-format", "cxc", str(source)], capture_output=True, timeout=30)
    assert checked.returncode == 0, checked.stderr.decode()
    result = json.loads(checked.stdout)
    (root / "lint-result.json").write_bytes(checked.stdout)
    assert not result["diagnostics"], result
    findings = result["findings"]
    assert len(findings) == 2 and {f["offset"] for f in findings} == set(actual), findings
    by_offset = {f["offset"]: f for f in findings}
    assert by_offset[expected_nodiscard]["rule"] == "CXLINT_NODISCARD_CONTRACT"
    assert by_offset[expected_nodiscard]["message"] == "Discarded result marked nodiscard. keep result"
    assert by_offset[expected_plain]["rule"] == "cx.ignored-result"
    assert all(f["length"] == 0 and "edit" not in f for f in findings), findings
    print("actual selected-callee discard points:", sorted(actual), "CXLINT exit:", checked.returncode)

if __name__ == "__main__":
    main()
