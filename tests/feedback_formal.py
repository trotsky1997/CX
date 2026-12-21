#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Audit the Lean proof and compare the exact rules used by cx ci to its model."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "formal/build/Feedback.lean"
POLICY = ROOT / "src/feedback_policy.hpp"
THEOREMS = {"valid_completion", "verified_success", "stale_dominates", "inadmissible", "ordered",
            "shortcut_lies", "bounded", "absent_in_denominator", "same_runner"}


def need(condition, info):
    if not condition:
        raise RuntimeError(info)


def run(args, cwd):
    result = subprocess.run(args, cwd=cwd, capture_output=True, encoding="utf-8", timeout=300)
    need(result.returncode == 0, (args, result.stdout[-800:], result.stderr[-800:]))
    return result.stdout


def audit(lean):
    rows, proofs = [], {}
    for line in run([lean, "-DwarningAsError=true", MODEL], ROOT).splitlines():
        if line.startswith(("gate ", "count ")):
            rows.append(line)
            continue
        match = re.fullmatch(r"'CX\.Build\.Feedback\.(\w+)' (?:does not depend on any axioms|"
                             r"depends on axioms: \[([^]]*)\])", line)
        need(match and match[1] not in proofs, line)
        axioms = (match[2] or "").split(", ") if match[2] else []
        need(set(axioms) <= {"propext", "Quot.sound", "Classical.choice"}, line)
        proofs[match[1]] = axioms
    need(set(proofs) == THEOREMS, proofs)
    need([x.split(" ")[:2] for x in rows] ==
         [[tag, str(i)] for tag, n in (("gate", 64), ("count", 8)) for i in range(n)], rows)
    return rows, proofs


def compare(cx, dest, rows):
    source = dest / "src"
    source.mkdir()
    shutil.copyfile(POLICY, source / POLICY.name)
    shutil.copyfile(ROOT / "tests/feedback_policy.cpp", source / "main.cpp")
    (dest / "cx.toml").write_text('[package]\nname = "evidence"\ncpp = 23\n'
                                 '[native]\nkind = "app"\nsources = ["src/main.cpp"]\n'
                                 '[safety]\nmode = "legacy"\n', encoding="utf-8")
    live = json.loads(run([cx, "run", "--offline", "--json"], dest))["stdout"].splitlines()
    need(len(live) == len(rows), len(live))
    for expected, actual in zip(rows, live):
        need(actual == expected, (expected, actual))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lean", default="lean")
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    rows, proofs = audit(args.lean)
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="feedback audit ") as dest:
        compare(args.cx.resolve(strict=True), Path(dest).resolve(), rows)
    report = {"format": "cx.feedback-audit/1", "cases": len(rows), "lean": run(
              [args.lean, "--version"], ROOT).strip(), "theorems": proofs,
              "sourceSha256": {str(p.relative_to(ROOT).as_posix()): hashlib.sha256(p.read_bytes()).hexdigest()
                               for p in (POLICY, MODEL, ROOT / "tests/feedback_policy.cpp")}}
    if args.out:
        with args.out.open("x", encoding="utf8") as out:
            print(json.dumps(report, indent=2), file=out)
    print(f"Lean 4 checked {len(proofs)} theorems. All {len(rows)} policy decisions matched.")


if __name__ == "__main__":
    main()
