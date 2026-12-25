# SPDX-License-Identifier: Apache-2.0
"""Exercise existing CXC noexcept boundary observations through real CXLINT."""
import argparse
import json
from pathlib import Path
import subprocess

SOURCE = """void escapes() noexcept { throw 1; }
void escapes_explicit() noexcept(true) { throw 2; }
void allowed() { throw 3; }
void allowed_explicit() noexcept(false) { throw 4; }
void caught() noexcept { try { throw 5; } catch (...) {} }
"""

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxlint", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "noexcept-boundaries.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    facts = root / "editor-facts.json"
    compiled = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native",
        "--compile-device=cpu", "-std=c++29", str(source)],
        capture_output=True, timeout=30)
    assert compiled.returncode == 0, compiled.stderr.decode()
    facts.write_bytes(compiled.stdout)
    report = json.loads(compiled.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    expected = {SOURCE.index("throw 1"), SOURCE.index("throw 2")}
    offsets = []
    lines = SOURCE.splitlines(keepends=True)
    for row in report["noexceptThrows"]:
        assert Path(row["file"]).resolve() == source
        assert row["nonthrowing"] and row["escapesBoundary"]
        start = sum(len(line.encode("utf-8")) for line in lines[:row["line"]-1]) + row["column"]-1
        assert SOURCE[start:start+5] == "throw"
        offsets.append(start)
    assert len(offsets) == 2 and set(offsets) == expected, report["noexceptThrows"]
    checked = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks", "CXLINT-NOEXCEPT-THROW",
        "--typed-facts", str(facts), "--typed-facts-format", "cxc", str(source)],
        capture_output=True, timeout=30)
    assert checked.returncode == 0, checked.stderr.decode()
    result = json.loads(checked.stdout)
    (root / "lint-result.json").write_bytes(checked.stdout)
    assert not result["diagnostics"], result
    findings = result["findings"]
    assert len(findings) == 2 and {f["offset"] for f in findings} == expected, findings
    assert all(f["rule"] == "CXLINT-NOEXCEPT-THROW" and f["length"] == 5 and "edit" not in f
               for f in findings), findings
    print("actual noexcept throw offsets:", sorted(expected), "CXLINT exit:", checked.returncode)

if __name__ == "__main__":
    main()
