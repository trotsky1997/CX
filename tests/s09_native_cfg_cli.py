#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Native Strict typed control-flow and LowIR dogfood."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import (
    absolute, compiler_steps, exec_receipts, exact_diagnostics,
    same_link_objects, safety_report, policy_ok as prior_policy_ok,
)

from s08_native_language_editions_cli import edition_steps

PACKAGE = "s09-native-cfg"
SOURCES = {"a.cpp", "main.cpp"}
PROFILE = {"scope": "native-machine-scope-v1", "fullStrict": False,
           "frontend": "CXCfronted"}
NEGATIVE = (
    ("uninitialized-merge", "CXN1003", 5),
    ("uninitialized-loop", "CXN1003", 7),
    ("unproved-loop", "CXN0001", 4),
    ("invalid-control", "frontend-control", 4),
)


def cfg_policy_ok(policy, summary):
    return (prior_policy_ok(policy, summary, edition=29) and
            summary["loopProofChecks"] >= 2 and
            summary["controlTransferChecks"] >= 2 and
            summary["cfgNodes"] > summary["functions"] and
            summary["cfgEdges"] > 0 and summary["cfgWorkSteps"] >= summary["cfgNodes"] and
            summary["cfgEdgeWorkSteps"] > 0 and summary["cfgRounds"] > 0 and
            summary["cfgBlocks"] > 0 and summary["cfgInstructions"] > 0)


def frontend_control_diagnostics(output, source, cwd, line):
    names = [str(source), str(source.relative_to(cwd))]
    position = re.compile(r'(?:^|[ \t])(?:' + '|'.join(re.escape(p) for p in names) +
                          r'):' + str(line) + r':[0-9]+(?::|[ \t])')
    valid = []
    for row in output.splitlines():
        at = position.search(row)
        if (at and row[at.end():].strip() == "jump label does not name an enclosing statement"
                and not re.search(r"\[CX[N0-9]", row)):
            valid.append(row)
    return valid


def program_executions(records, exe, cwd):
    return [row for row in records if absolute(row["exe"], cwd) == exe
            or Path(row["exe"]).name == PACKAGE]


def observed_work(records, cxc, root):
    compiles, links = compiler_steps(records, cxc, root)
    return {"nativeCompileInvocations": len(compiles),
            "nativeInternalLinkInvocations": len(links),
            "appInvocations": sum(Path(row["exe"]).name == PACKAGE for row in records)}


def require_good(records, cxc, root, exe, execute, unit_reports=None):
    compiles, links = edition_steps(records, cxc, root, 29)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    assert len(program_executions(records, exe, root)) == int(execute), records
    reports = {}
    for name, step in compiles.items():
        assert step["object"].read_bytes()[:4] == b"\x7fELF", step
        policy, summary, diagnostics = safety_report(step["sidecar"])
        assert cfg_policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        reports[name] = {"policy": policy, "summary": summary}
        if unit_reports is not None:
            unit = unit_reports[name]
            assert absolute(unit["source"], root) == step["source"], unit
            assert absolute(unit["object"], root) == step["object"], unit
            assert not unit["cached"], unit
            assert unit["nativeSafety"] == reports[name], unit
    return reports


def require_bad(records, cxc, root, exe, result, kind, line):
    compiles, links = edition_steps(records, cxc, root, 29)
    assert "a.cpp" in compiles and not links, (compiles, links)
    assert not program_executions(records, exe, root), records
    bad = compiles["a.cpp"]
    assert not bad["object"].exists() and not bad["sidecar"].exists(), bad
    output = result.stderr + "\n" + result.stdout
    if kind == "frontend-control":
        matches = frontend_control_diagnostics(output, bad["source"], root, line)
    else:
        matches = exact_diagnostics(output, bad["source"], root, kind, line)
    assert matches, (kind, line, result.stderr, result.stdout)
    return {"rejectionKind": kind if kind == "frontend-control" else "native-strict",
            "actualDiagnostic": matches, "strictInvocationObserved": True,
            "rejectedObjectAbsent": True, "acceptedSidecarAbsent": True,
            "linkInvoked": False, "staleExecuted": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    cx, cxc = args.cx.resolve(), args.cxc.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s09-native-cfg"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipt_dir = args.receipts.resolve() if args.receipts else None
    if receipt_dir:
        receipt_dir.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s09-native-cfg-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        work = []
        started = time.monotonic()

        def call(label, *cmd):
            trace = root / (label + ".exec")
            result = subprocess.run([args.strace, "-f", "-e", "trace=execve", "-s", "16384",
                                     "-o", str(trace), str(cx), *cmd],
                                    cwd=root, env=env, capture_output=True,
                                    text=True, timeout=180)
            records = exec_receipts(trace.read_text())
            if receipt_dir:
                shutil.copyfile(trace, receipt_dir / trace.name)
                (receipt_dir / (label + ".stdout")).write_text(result.stdout)
                (receipt_dir / (label + ".stderr")).write_text(result.stderr)
                (receipt_dir / (label + ".exit")).write_text(str(result.returncode))
                try:
                    compiles, _ = compiler_steps(records, cxc, root)
                    for name, step in compiles.items():
                        if step["sidecar"].is_file():
                            shutil.copyfile(step["sidecar"], receipt_dir / (label + "." + name + ".jsonl"))
                except AssertionError:
                    pass
            assert records, (label, result)
            work.append({"step": label, **observed_work(records, cxc, root)})
            return result, records

        build, records = call("good-build", "build", "--offline", "--json", "-j1")
        assert build.returncode == 0, build
        doc = json.loads(build.stdout)
        report = doc.get("data", doc)
        assert report["nativeSafety"] == PROFILE, report
        assert report["compiler"]["engine"] == "native" and report["compiler"]["frontend"] == "CXCfronted", report["compiler"]
        assert report["compiled"] == 2 and len(report["units"]) == 2, report
        assert len(report["outputs"]) == 1, report
        exe = absolute(next(iter(report["outputs"].values())), root)
        assert exe.read_bytes()[:4] == b"\x7fELF"
        units = {Path(u["source"]).name: u for u in report["units"]}
        assert set(units) == SOURCES, units
        accepted = require_good(records, cxc, root, exe, False, units)
        run, records = call("good-run", "run", "--offline")
        assert run.returncode == 42, run
        require_good(records, cxc, root, exe, True)

        before = (root / "a.cpp").read_bytes()
        failures = {}
        for case, kind, line in NEGATIVE:
            (root / "a.cpp").write_bytes((fixture / "changes" / (case + ".a.cpp")).read_bytes())
            bad, records = call(case, "run", "--offline")
            assert bad.returncode not in (0, 42), bad
            failures[case] = require_bad(records, cxc, root, exe, bad, kind, line)
            (root / "a.cpp").write_bytes(before)
            recovered, records = call(case + "-restored", "run", "--offline")
            assert recovered.returncode == 42, recovered
            require_good(records, cxc, root, exe, True)
        output = {"nativeSafety": PROFILE, "actualIndependentLink": True,
                  "nativeObjects": 2, "namedControlWitness": True,
                  "externalCallClaimed": False, "acceptedReports": accepted,
                  "programExit": 42, "failedUpdates": failures, "recoveredExit": 42,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(step[key] for step in work)
                    for key in ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}
        if receipt_dir:
            (receipt_dir / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
