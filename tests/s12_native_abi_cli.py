#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Native Strict scalar ABI and explicit ordinary Native cross-TU dogfood."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import (
    absolute, compiler_steps, exec_receipts, exact_diagnostics,
    same_link_objects, safety_report, policy_ok as prior_policy_ok,
)

from s08_native_language_editions_cli import edition_steps
from s11_native_machine_elf import inspect_object
from s12_native_abi_ordinary import ordinary_native_pair

PACKAGE = "s12-native-abi"
SOURCES = {"a.cpp", "main.cpp"}
PROFILE = {"scope": "native-runtime-scope-v1", "fullStrict": False,
           "frontend": "CXCfronted"}
NEGATIVE = (
    ("unproved-external", "CXN0001", 4),
    ("unproved-variadic", "CXN0001", 2),
    ("unproved-pointer-signature", "CXN0001", 2),
)
# Itanium source symbol identities for the concrete eight-int overload.
OBJECT_FUNCTIONS = {
    "main.cpp": ({"main"}, {"_Z11abi_primaryiiiiiiii"}),
    "a.cpp": ({"_Z9auxiliaryv"}, {"_Z7abi_auxiiiiiiii"}),
}


def abi_policy_ok(policy, summary):
    return (prior_policy_ok(policy, summary, edition=26) and
            summary["selectedCallChecks"] >= 4 and summary["abiCalls"] >= 4 and
            summary["abiRegisterArguments"] >= 18 and
            summary["abiStackArguments"] >= 6 and summary["abiMangledSymbols"] > 0)


def object_witness(data, name, summary):
    assert len(data) == summary["objectBytes"], (name, len(data), summary["objectBytes"])
    observed = inspect_object(data, *OBJECT_FUNCTIONS[name])
    assert observed["executableBytes"] > 0 and observed["relocationCount"] >= 2, observed
    return observed


def program_executions(records, exe, cwd):
    return [row for row in records if absolute(row["exe"], cwd) == exe
            or Path(row["exe"]).name == PACKAGE]


def observed_work(records, cxc, root):
    compiles, links = compiler_steps(records, cxc, root)
    return {"nativeCompileInvocations": len(compiles),
            "nativeInternalLinkInvocations": len(links),
            "appInvocations": sum(Path(row["exe"]).name == PACKAGE for row in records)}


def require_good(records, cxc, root, exe, execute, unit_reports=None):
    compiles, links = edition_steps(records, cxc, root, 26)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    assert len(program_executions(records, exe, root)) == int(execute), records
    reports = {}
    for name, step in compiles.items():
        policy, summary, diagnostics = safety_report(step["sidecar"])
        assert abi_policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        actual_report = {"policy": policy, "summary": summary}
        observed = object_witness(step["object"].read_bytes(), name, summary)
        reports[name] = {**actual_report, "objectObservation": observed}
        if unit_reports is not None:
            unit = unit_reports[name]
            assert absolute(unit["source"], root) == step["source"], unit
            assert absolute(unit["object"], root) == step["object"], unit
            assert not unit["cached"], unit
            assert unit["nativeSafety"] == actual_report, unit
    return reports


def require_bad(records, cxc, root, exe, result, kind, line):
    compiles, links = edition_steps(records, cxc, root, 26)
    assert "a.cpp" in compiles and not links, (compiles, links)
    assert not program_executions(records, exe, root), records
    bad = compiles["a.cpp"]
    assert not bad["object"].exists() and not bad["sidecar"].exists(), bad
    output = result.stderr + "\n" + result.stdout
    matches = exact_diagnostics(output, bad["source"], root, kind, line)
    assert matches, (kind, line, result.stderr, result.stdout)
    return {"rejectionKind": "native-strict",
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
    fixture = Path(__file__).resolve().parent / "fixtures/s12-native-abi"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipt_dir = args.receipts.resolve() if args.receipts else None
    if receipt_dir:
        receipt_dir.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s12-native-abi-", dir=args.work) as tmp:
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
                            if step["object"].is_file():
                                # Preserve actual accepted ET_REL output as read-only evidence.
                                shutil.copyfile(step["object"], receipt_dir / (label + "." + name + ".o"))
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
                  "nativeObjects": 2, "actualScalarAbiCallRelocations": True, "strictCrossTuClaimed": False,
                  "externalCallClaimed": False, "acceptedReports": accepted,
                  "programExit": 42, "failedUpdates": failures, "recoveredExit": 42,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(step[key] for step in work)
                    for key in ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}
        # Explicitly separate ordinary Native ABI interoperability from
        # default Strict: there is never a retry/fallback for a rejected
        # Strict source, and no accepted Strict report is fabricated.
        ordinary_receipts = receipt_dir / "ordinary-native" if receipt_dir else None
        if ordinary_receipts:
            ordinary_receipts.mkdir()
        output["ordinaryNativeInterop"] = ordinary_native_pair(
            cxc, root, env, args.strace, ordinary_receipts)
        output["completeElapsedSeconds"] = time.monotonic() - started
        if receipt_dir:
            (receipt_dir / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
