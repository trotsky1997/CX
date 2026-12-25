#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Native Strict language edition and selected feature dogfood."""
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

PACKAGE = "s08-native-language-editions"
SOURCES = {"a.cpp", "main.cpp"}
PROFILE = {"scope": "native-language-edition-scope-v1", "fullStrict": False,
           "frontend": "CXCfronted"}
# The current Native admitted scalar feature subset is not a claim of
# complete C++23, C++26 or experimental C++29 implementation.
NEGATIVE = (
    ("uninitialized-copy", "CXN1003", 4),
    ("alias-outside", "frontend-alias-scope", 4),
    ("deleted-call", "frontend-deleted", 5),
)
FRONTEND_REJECTIONS = {
    "frontend-alias-scope": re.compile(r"^undeclared function name$", re.IGNORECASE),
    "frontend-deleted": re.compile(r"^use of a deleted function: choose signed input$", re.IGNORECASE),
    "frontend-edition": re.compile(r"^a deleted function reason requires C\+\+26$", re.IGNORECASE),
}


def edition_policy_ok(policy, summary, edition):
    return prior_policy_ok(policy, summary, edition=edition) and summary["editionFeatureChecks"] > 0


def edition_steps(records, cxc, cwd, edition):
    compiles, links = compiler_steps(records, cxc, cwd)
    for row in records:
        if absolute(row["exe"], cwd) == cxc and "-c" in row["argv"]:
            standards = [flag for flag in row["argv"] if flag.startswith("-std=")]
            assert standards == [f"-std=c++{edition}"], row
    return compiles, links


def frontend_feature_diagnostics(output, source, cwd, line, kind):
    names = [str(source), str(source.relative_to(cwd))]
    position = re.compile(r'(?:^|[ \t])(?:' + '|'.join(re.escape(p) for p in names) +
                          r'):' + str(line) + (r':12(?::|[ \t])' if kind == "frontend-alias-scope"
                                              else r':[0-9]+(?::|[ \t])'))
    valid = []
    for row in output.splitlines():
        at = position.search(row)
        if at and FRONTEND_REJECTIONS[kind].search(row[at.end():].strip()) and not re.search(r"\[CX[N0-9]", row):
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


def require_good(records, cxc, root, exe, execute, edition, unit_reports=None):
    compiles, links = edition_steps(records, cxc, root, edition)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    assert len(program_executions(records, exe, root)) == int(execute), records
    reports = {}
    for name, step in compiles.items():
        assert step["object"].read_bytes()[:4] == b"\x7fELF", step
        policy, summary, diagnostics = safety_report(step["sidecar"])
        assert edition_policy_ok(policy, summary, edition) and not diagnostics, (name, policy, summary, diagnostics)
        reports[name] = {"policy": policy, "summary": summary}
        if unit_reports is not None:
            unit = unit_reports[name]
            assert absolute(unit["source"], root) == step["source"], unit
            assert absolute(unit["object"], root) == step["object"], unit
            assert not unit["cached"], unit
            assert unit["nativeSafety"] == reports[name], unit
    return reports


def require_bad(records, cxc, root, exe, result, kind, line, edition):
    compiles, links = edition_steps(records, cxc, root, edition)
    assert "a.cpp" in compiles and not links, (compiles, links)
    assert not program_executions(records, exe, root), records
    bad = compiles["a.cpp"]
    assert not bad["object"].exists() and not bad["sidecar"].exists(), bad
    output = result.stderr + "\n" + result.stdout
    if kind in FRONTEND_REJECTIONS:
        matches = frontend_feature_diagnostics(output, bad["source"], root, line, kind)
    else:
        matches = exact_diagnostics(output, bad["source"], root, kind, line)
    assert matches, (kind, line, result.stderr, result.stdout)
    return {"rejectionKind": kind if kind in FRONTEND_REJECTIONS else "native-strict",
            "actualDiagnostic": matches, "cxxEdition": edition, "strictInvocationObserved": True,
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
    fixture = Path(__file__).resolve().parent / "fixtures/s08-native-language-editions"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipt_dir = args.receipts.resolve() if args.receipts else None
    if receipt_dir:
        receipt_dir.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s08-native-edition-", dir=args.work) as tmp:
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
        accepted = {"23": require_good(records, cxc, root, exe, False, 23, units)}
        run, records = call("good-run", "run", "--offline")
        assert run.returncode == 42, run
        require_good(records, cxc, root, exe, True, 23)

        manifest = root / "cx.toml"
        original_manifest = manifest.read_text()
        def select_edition(edition):
            manifest.write_text(original_manifest.replace("cpp = 23", f"cpp = {edition}"))

        # C++26 P2573 selected signed overload; the unsigned overload has
        # a reason-bearing deleted declaration. C++23 must reject this
        # newer feature and not execute a previously built native program.
        revised = (fixture / "changes/deleted-reason.a.cpp").read_bytes()
        (root / "a.cpp").write_bytes(revised)
        select_edition(26)
        run, records = call("good-26", "run", "--offline")
        assert run.returncode == 42, run
        accepted["26"] = require_good(records, cxc, root, exe, True, 26)

        select_edition(23)
        bad, records = call("wrong-edition", "run", "--offline")
        assert bad.returncode not in (0, 42), bad
        failures = {"wrong-edition": require_bad(
            records, cxc, root, exe, bad, "frontend-edition", 2, 23)}
        select_edition(26)
        recovered, records = call("wrong-edition-restored", "run", "--offline")
        assert recovered.returncode == 42, recovered
        require_good(records, cxc, root, exe, True, 26)

        select_edition(29)
        run, records = call("good-29", "run", "--offline")
        assert run.returncode == 42, run
        accepted["29"] = require_good(records, cxc, root, exe, True, 29)

        for case, kind, line in NEGATIVE:
            (root / "a.cpp").write_bytes((fixture / "changes" / (case + ".a.cpp")).read_bytes())
            bad, records = call(case, "run", "--offline")
            assert bad.returncode not in (0, 42), bad
            failures[case] = require_bad(records, cxc, root, exe, bad, kind, line, 29)
            (root / "a.cpp").write_bytes(revised)
            recovered, records = call(case + "-restored", "run", "--offline")
            assert recovered.returncode == 42, recovered
            require_good(records, cxc, root, exe, True, 29)
        output = {"nativeSafety": PROFILE, "actualIndependentLink": True,
                  "nativeObjectsPerBuild": 2, "editions": [23, 26, 29],
                  "externalCallClaimed": False, "acceptedReportsByEdition": accepted,
                  "programExit": 42, "failedUpdates": failures, "recoveredExit": 42,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(step[key] for step in work)
                    for key in ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}
        if receipt_dir:
            (receipt_dir / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
