#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Native Strict scalar constant-evaluation dogfood."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import language_rules_ok
from s01_native_first_dogfood_cli import (
    absolute, compiler_steps, exec_receipts, exact_diagnostics,
    same_link_objects, safety_report,
)

PACKAGE = "s07-native-constant-evaluation"
SOURCES = {"a.cpp", "main.cpp"}
PROFILE = {"scope": "native-runtime-scope-v1", "fullStrict": False,
           "frontend": "CXCfronted"}
NEGATIVE = (
    ("runtime-immediate", "frontend-immediate", 4),
    ("constant-overflow", "frontend-overflow", 3),
    ("unproved-constexpr-runtime", "CX3008", 3),
)
# Immediate invocation with a runtime argument and an overflow in a
# mandatory constant initializer are frontend semantic failures, not
# fabricated Strict reports.
FRONTEND_REJECTIONS = {
    "frontend-immediate": re.compile(r"constant expression|immediate invocation|consteval.*(?:runtime|constant)", re.IGNORECASE),
    "frontend-overflow": re.compile(r"^an arithmetic operation with an undefined result$"),
}


def constant_policy_ok(policy, summary):
    return (language_rules_ok(policy, summary) and policy.get("kind") == "policy" and
            policy.get("schema") == "cxc.native.safety.v1" and
            policy.get("backend") == "native" and policy.get("mode") == 1 and
            policy.get("frontend") == PROFILE["frontend"] and
            policy.get("scope") == PROFILE["scope"] and policy.get("fullStrict") is False and
            type(policy.get("cxxEdition")) is int and policy["cxxEdition"] == 26 and
            summary.get("kind") == "summary" and summary.get("accepted") is True and
            summary.get("functions", 0) > 0 and
            summary.get("initializedFunctions") == summary.get("functions") and
            type(summary.get("referenceBindings")) is int and summary["referenceBindings"] >= 0 and
            type(summary.get("closedAliasReads")) is int and summary["closedAliasReads"] >= 0 and
            type(summary.get("typeIdentityChecks")) is int and summary["typeIdentityChecks"] >= 0 and
            type(summary.get("lookupIdentityChecks")) is int and summary["lookupIdentityChecks"] >= 0 and
            type(summary.get("conversionChecks")) is int and summary["conversionChecks"] >= 0 and
            type(summary.get("selectedCallChecks")) is int and summary["selectedCallChecks"] > 0 and
            type(summary.get("templateInstanceChecks")) is int and summary["templateInstanceChecks"] >= 0 and
            type(summary.get("templateCallChecks")) is int and summary["templateCallChecks"] >= 0 and
            type(summary.get("templateInstanceReuses")) is int and summary["templateInstanceReuses"] >= 0 and
            type(summary.get("constraintSelectionChecks")) is int and summary["constraintSelectionChecks"] >= 0 and
            type(summary.get("specializationChecks")) is int and summary["specializationChecks"] >= 0 and
            type(summary.get("normalizedConstraintSelectionChecks")) is int and summary["normalizedConstraintSelectionChecks"] >= 0 and
            type(summary.get("constantValueChecks")) is int and summary["constantValueChecks"] > 0 and
            type(summary.get("constantCallChecks")) is int and summary["constantCallChecks"] > 0 and
            type(summary.get("editionFeatureChecks")) is int and summary["editionFeatureChecks"] >= 0 and
            type(summary.get("loopProofChecks")) is int and summary["loopProofChecks"] >= 0 and
            type(summary.get("controlTransferChecks")) is int and summary["controlTransferChecks"] >= 0 and
            type(summary.get("cfgNodes")) is int and summary["cfgNodes"] >= summary["functions"] and
            type(summary.get("cfgEdges")) is int and summary["cfgEdges"] >= 0 and
            type(summary.get("cfgWorkSteps")) is int and summary["cfgWorkSteps"] >= summary["cfgNodes"] and
            type(summary.get("cfgEdgeWorkSteps")) is int and summary["cfgEdgeWorkSteps"] >= 0 and
            type(summary.get("cfgScheduleNodeSteps")) is int and summary["cfgScheduleNodeSteps"] > 0 and
            type(summary.get("cfgScheduleEdgeSteps")) is int and summary["cfgScheduleEdgeSteps"] >= 0 and
            type(summary.get("objectLayoutChecks")) is int and summary["objectLayoutChecks"] >= 0 and
            type(summary.get("objectLifetimeChecks")) is int and summary["objectLifetimeChecks"] >= 0 and
            type(summary.get("memberAccessChecks")) is int and summary["memberAccessChecks"] >= 0 and
            type(summary.get("objectCallChecks")) is int and summary["objectCallChecks"] >= 0 and
            type(summary.get("objectMemoryRegions")) is int and summary["objectMemoryRegions"] >= 0 and
            type(summary.get("objectFieldReads")) is int and summary["objectFieldReads"] >= 0 and
            type(summary.get("objectFieldWrites")) is int and summary["objectFieldWrites"] >= 0 and
            type(summary.get("machineFunctions")) is int and 0 < summary["machineFunctions"] <= summary["functions"] and
            type(summary.get("machineInstructions")) is int and summary["machineInstructions"] >= summary["machineFunctions"] and
            type(summary.get("machineCodeBytes")) is int and summary["machineCodeBytes"] >= summary["machineInstructions"] and
            type(summary.get("machineBranchChecks")) is int and summary["machineBranchChecks"] >= 0 and
            type(summary.get("machineRelocationChecks")) is int and summary["machineRelocationChecks"] >= 0 and
            type(summary.get("machineSectionChecks")) is int and summary["machineSectionChecks"] > 0 and
            type(summary.get("machineSymbolChecks")) is int and summary["machineSymbolChecks"] >= summary["machineFunctions"] and
            type(summary.get("machineMirInstructions")) is int and summary["machineMirInstructions"] > 0 and
            type(summary.get("machinePrunedFunctions")) is int and summary["machinePrunedFunctions"] >= 0 and
            type(summary.get("abiFunctions")) is int and summary["abiFunctions"] == summary["machineFunctions"] + summary["machinePrunedFunctions"] and
            type(summary.get("abiCalls")) is int and summary["abiCalls"] >= 0 and
            type(summary.get("abiParameterChecks")) is int and summary["abiParameterChecks"] >= 0 and
            type(summary.get("abiRegisterArguments")) is int and summary["abiRegisterArguments"] >= 0 and
            type(summary.get("abiStackArguments")) is int and summary["abiStackArguments"] >= 0 and
            summary["abiParameterChecks"] == summary["abiRegisterArguments"] + summary["abiStackArguments"] and
            type(summary.get("abiStackArgumentBytes")) is int and summary["abiStackArgumentBytes"] == 8 * summary["abiStackArguments"] and
            type(summary.get("abiReturnChecks")) is int and summary["abiReturnChecks"] >= summary["abiFunctions"] and
            type(summary.get("abiSymbolChecks")) is int and summary["abiSymbolChecks"] == summary["machineFunctions"] and
            type(summary.get("abiMangledSymbols")) is int and summary["abiMangledSymbols"] >= 0 and
            type(summary.get("abiCLinkageSymbols")) is int and summary["abiCLinkageSymbols"] >= 0 and
            type(summary.get("runtimeFunctionChecks")) is int and summary["runtimeFunctionChecks"] >= 0 and
            type(summary.get("runtimeCallChecks")) is int and summary["runtimeCallChecks"] >= 0 and
            type(summary.get("noexceptFunctionChecks")) is int and summary["noexceptFunctionChecks"] >= 0 and
            type(summary.get("noexceptExpressionChecks")) is int and summary["noexceptExpressionChecks"] >= 0 and
            summary["abiMangledSymbols"] + summary["abiCLinkageSymbols"] <= summary["abiSymbolChecks"] and
            summary.get("validatedABI") is True and
            type(summary.get("objectBytes")) is int and summary["objectBytes"] >= summary["machineCodeBytes"] and
            summary.get("validatedMachine") is True and summary.get("validatedObject") is True and
            (summary["objectMemoryRegions"] == 0 or
             (summary["objectLayoutChecks"] > 0 and summary["objectLifetimeChecks"] > 0)) and
            type(summary.get("cfgRounds")) is int and summary["cfgRounds"] >= 0 and
            type(summary.get("cfgBlocks")) is int and summary["cfgBlocks"] >= 0 and
            type(summary.get("cfgInstructions")) is int and summary["cfgInstructions"] >= 0 and
            summary.get("validatedLowIR") is True and
            type(summary.get("constantOnlyFunctions")) is int and summary["constantOnlyFunctions"] >= 0 and
            type(summary.get("sourceFunctionsChecked")) is int and
            summary["sourceFunctionsChecked"] == summary["functions"] + summary["constantOnlyFunctions"] and
            summary.get("errors") == 0 and summary.get("unsafe") == 0)


def frontend_constant_diagnostics(output, source, cwd, line, kind):
    names = [str(source), str(source.relative_to(cwd))]
    position = re.compile(r'(?:^|[ \t])(?:' + '|'.join(re.escape(p) for p in names) +
                          r'):' + str(line) + (r':27(?::|[ \t])' if kind == "frontend-overflow"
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


def require_good(records, cxc, root, exe, execute, unit_reports=None):
    compiles, links = compiler_steps(records, cxc, root)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    assert len(program_executions(records, exe, root)) == int(execute), records
    reports = {}
    for name, step in compiles.items():
        assert step["object"].read_bytes()[:4] == b"\x7fELF", step
        policy, summary, diagnostics = safety_report(step["sidecar"])
        assert constant_policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        reports[name] = {"policy": policy, "summary": summary}
        if unit_reports is not None:
            unit = unit_reports[name]
            assert absolute(unit["source"], root) == step["source"], unit
            assert absolute(unit["object"], root) == step["object"], unit
            assert not unit["cached"], unit
            assert unit["nativeSafety"] == reports[name], unit
    return reports


def require_bad(records, cxc, root, exe, result, kind, line):
    compiles, links = compiler_steps(records, cxc, root)
    assert "a.cpp" in compiles and not links, (compiles, links)
    assert not program_executions(records, exe, root), records
    bad = compiles["a.cpp"]
    assert not bad["object"].exists() and not bad["sidecar"].exists(), bad
    output = result.stderr + "\n" + result.stdout
    if kind in FRONTEND_REJECTIONS:
        matches = frontend_constant_diagnostics(output, bad["source"], root, line, kind)
    else:
        matches = exact_diagnostics(output, bad["source"], root, kind, line)
    assert matches, (kind, line, result.stderr, result.stdout)
    return {"rejectionKind": kind if kind in FRONTEND_REJECTIONS else "native-strict",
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
    fixture = Path(__file__).resolve().parent / "fixtures/s07-native-constant-evaluation"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipt_dir = args.receipts.resolve() if args.receipts else None
    if receipt_dir:
        receipt_dir.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s07-native-constant-", dir=args.work) as tmp:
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
                  "nativeObjects": 2, "sameTuClosedCall": True,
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
