#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default CX/Native scalar-profile multi-source dogfood and stale-output gate."""
import argparse
import ast
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

PACKAGE = "s01-native-first-dogfood"
SOURCES = {"a.cpp", "main.cpp"}
PROFILE = {"scope": "native-runtime-scope-v1", "fullStrict": False,
           "frontend": "CXCfronted"}
STRING = r'"(?:[^"\\]|\\.)*"'
EXEC = re.compile(r'execve\((' + STRING + r'), \[(.*?)\],.*\)\s+=\s+0$')
PID = re.compile(r'^\s*(?:\[pid\s+)?(\d+)\]?\s+')
FORBIDDEN = re.compile(
    r'(?:^|-)(?:cc1plus|cc1|gcc|g\+\+|clang(?:\+\+)?|cc|collect2|ld(?:\.lld)?)(?:$|[-0-9])'
)


def exec_receipts(records):
    """Parse successful strace execve receipts including interrupted/resumed lines."""
    pending = {}
    out = []
    for raw in records.splitlines():
        match = PID.match(raw)
        pid = match.group(1) if match else ""
        line = raw[match.end():] if match else raw
        if "execve(" in line and "<unfinished ...>" in line:
            pending[pid] = line.replace("<unfinished ...>", "").rstrip()
            continue
        if "<... execve resumed>" in line:
            if pid not in pending:
                continue
            line = pending.pop(pid) + line.split("<... execve resumed>", 1)[1]
        match = EXEC.search(line)
        if match:
            path = ast.literal_eval(match.group(1))
            argv = [ast.literal_eval(arg) for arg in re.findall(STRING, match.group(2))]
            out.append({"exe": path, "argv": argv})
    return out


def absolute(path, cwd):
    p = Path(path)
    return (p if p.is_absolute() else cwd / p).resolve()


def flag_path(argv, flag, cwd):
    """Extract a real file argument, never synthesize a report/object name."""
    for i, arg in enumerate(argv):
        if arg == flag and i + 1 < len(argv):
            return absolute(argv[i + 1], cwd)
        if arg.startswith(flag + "="):
            return absolute(arg.split("=", 1)[1], cwd)
    raise AssertionError(f"missing {flag}: {argv}")


def safety_report(path):
    events = [json.loads(line) for line in path.read_text().splitlines() if line.strip()]
    assert events and events[0].get("kind") == "policy", (path, events)
    assert events[-1].get("kind") == "summary", (path, events)
    assert all(e.get("kind") == "diagnostic" for e in events[1:-1]), (path, events)
    return events[0], events[-1], events[1:-1]


RULES_SCOPE = "native-language-rules-v1"
RULE_COUNTERS = ("integerRuleFunctions", "integerRuleChecks", "integerRuleProved",
                 "integerRuleWorkSteps", "integerRuleStateCells", "sharedLoanChecks",
                 "exclusiveLoanChecks", "lexicalLoanEnds", "mutableAliasWrites")


def language_rules_ok(policy, summary):
    return (policy.get("rulesScope") == RULES_SCOPE and
            all(type(summary.get(key)) is int and summary[key] >= 0 for key in RULE_COUNTERS) and
            summary["integerRuleChecks"] == summary["integerRuleProved"] and
            summary["integerRuleFunctions"] <= summary.get("functions", 0) and
            ((summary["integerRuleFunctions"] == 0 and
              summary["integerRuleChecks"] == summary["integerRuleProved"] ==
              summary["integerRuleWorkSteps"] == summary["integerRuleStateCells"] == 0) or
             (summary["integerRuleFunctions"] > 0 and summary["integerRuleWorkSteps"] > 0)) and
            (summary["mutableAliasWrites"] == 0 or summary["exclusiveLoanChecks"] > 0))


def policy_ok(policy, summary, edition=26):
    return (language_rules_ok(policy, summary) and policy.get("kind") == "policy" and
            policy.get("schema") == "cxc.native.safety.v1" and
            policy.get("backend") == "native" and policy.get("frontend") == PROFILE["frontend"] and
            policy.get("mode") == 1 and
            policy.get("scope") == PROFILE["scope"] and policy.get("fullStrict") is False and
            type(policy.get("cxxEdition")) is int and policy["cxxEdition"] == edition and
            summary.get("kind") == "summary" and summary.get("accepted") is True and
            summary.get("functions", 0) > 0 and
            summary.get("initializedFunctions") == summary.get("functions") and
            type(summary.get("referenceBindings")) is int and summary["referenceBindings"] >= 0 and
            type(summary.get("closedAliasReads")) is int and summary["closedAliasReads"] >= 0 and
            type(summary.get("typeIdentityChecks")) is int and summary["typeIdentityChecks"] >= 0 and
            type(summary.get("lookupIdentityChecks")) is int and summary["lookupIdentityChecks"] >= 0 and
            type(summary.get("conversionChecks")) is int and summary["conversionChecks"] >= 0 and
            type(summary.get("selectedCallChecks")) is int and summary["selectedCallChecks"] >= 0 and
            type(summary.get("templateInstanceChecks")) is int and summary["templateInstanceChecks"] >= 0 and
            type(summary.get("templateCallChecks")) is int and summary["templateCallChecks"] >= 0 and
            type(summary.get("templateInstanceReuses")) is int and summary["templateInstanceReuses"] >= 0 and
            type(summary.get("constraintSelectionChecks")) is int and summary["constraintSelectionChecks"] >= 0 and
            type(summary.get("specializationChecks")) is int and summary["specializationChecks"] >= 0 and
            type(summary.get("normalizedConstraintSelectionChecks")) is int and summary["normalizedConstraintSelectionChecks"] >= 0 and
            type(summary.get("constantValueChecks")) is int and summary["constantValueChecks"] >= 0 and
            type(summary.get("constantCallChecks")) is int and summary["constantCallChecks"] >= 0 and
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
            summary.get("errors") == 0 and
            summary.get("unsafe") == 0)


def compiler_steps(records, cxc, cwd):
    """The only compiling process is the actual Native CXC, not a hosted fallback."""
    compiles = {}
    links = []
    for row in records:
        exe = absolute(row["exe"], cwd)
        argv = row["argv"]
        assert not FORBIDDEN.search(exe.name), row
        if exe != cxc:
            continue
        if "-c" in argv:
            assert "--backend=native" in argv and "--strict" in argv, row
            assert "-nostdinc" in argv and "-nostdinc++" in argv, row
            candidates = [absolute(arg, cwd) for arg in argv if Path(arg).name in SOURCES]
            assert len(candidates) == 1, row
            file = candidates[0]
            assert file.parent == cwd and file.name not in compiles, row
            obj = flag_path(argv, "-o", cwd)
            compiles[file.name] = {
                "source": file,
                "object": obj,
                "requested_report": flag_path(argv, "--safety-report", cwd),
                # CX publishes accepted evidence beside the generated object;
                # CXC's per-invocation report lives in a temporary directory.
                "sidecar": Path(str(obj) + ".native-safety.jsonl"),
            }
        elif "--linker=cxclinker" in argv:
            assert "--backend=native" in argv, row
            links.append(row)
    return compiles, links


def program_executions(records, exe, cwd):
    # No alternate output with the same configured package name may be launched
    # to get around the stale-executable test.
    return [r for r in records
            if absolute(r["exe"], cwd) == exe or Path(r["exe"]).name == PACKAGE]


def same_link_objects(link, compiles, cwd):
    """A two-source build must really link both distinct emitted Native objects."""
    args = {absolute(arg, cwd) for arg in link["argv"] if arg.endswith(".o")}
    required = {v["object"] for v in compiles.values()}
    assert len(required) == len(SOURCES) and required <= args, (required, args, link)


def require_good(records, cxc, cwd, exe, execute, unit_reports=None):
    compiles, links = compiler_steps(records, cxc, cwd)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, cwd)
    assert len(program_executions(records, exe, cwd)) == int(execute), records
    reports = {}
    for name, step in compiles.items():
        assert step["object"].read_bytes()[:4] == b"\x7fELF", step
        policy, summary, diag = safety_report(step["sidecar"])
        assert policy_ok(policy, summary) and not diag, (name, policy, summary, diag)
        reports[name] = {"policy": policy, "summary": summary}
        if unit_reports is not None:
            unit = unit_reports[name]
            assert absolute(unit["source"], cwd) == step["source"], unit
            assert absolute(unit["object"], cwd) == step["object"], unit
            assert not unit["cached"], unit
            assert unit["nativeSafety"]["policy"] == policy, unit
            assert unit["nativeSafety"]["summary"] == summary, unit
    return reports


def exact_diagnostics(output, source, cwd, expected, line):
    paths = [str(source), str(source.relative_to(cwd))]
    pattern = re.compile(r'(?:^|[ \t])(?:' + '|'.join(re.escape(p) for p in paths) +
                         r'):' + str(line) + r':[0-9]+[ \t]+\[' +
                         re.escape(expected) + r'\]')
    return [row for row in output.splitlines() if pattern.search(row)]


def require_bad(records, cxc, cwd, exe, result, expected, line):
    compiles, links = compiler_steps(records, cxc, cwd)
    assert "a.cpp" in compiles, compiles
    assert not links and not program_executions(records, exe, cwd), records
    bad = compiles["a.cpp"]
    assert not bad["object"].exists(), f"rejected source still has object: {bad['object']}"
    assert not bad["sidecar"].exists(), f"rejected source still has accepted sidecar: {bad['sidecar']}"
    # CX intentionally removes rejected reports/objects and the temporary
    # compile directory is not a stable API. Preserve the genuine caller
    # diagnostic forwarded by CX, tied to the observed Strict compiler step,
    # rather than fabricating a rejected persistent JSONL.
    matches = exact_diagnostics(result.stderr + "\n" + result.stdout,
                                bad["source"], cwd, expected, line)
    assert matches, (expected, line, result.stderr, result.stdout)
    return {"actualDiagnostic": matches, "strictInvocationObserved": True,
            "rejectedObjectAbsent": True, "acceptedSidecarAbsent": True,
            "linkInvoked": False, "staleExecuted": False}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path, required=True)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx, cxc = args.cx.resolve(), args.cxc.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s01-native-first-dogfood"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipt_dir = args.receipts.resolve() if args.receipts else None
    if receipt_dir:
        receipt_dir.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="s01-native-first-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        def preserve(label, records, result):
            if receipt_dir:
                (receipt_dir / (label + ".stdout")).write_text(result.stdout)
                (receipt_dir / (label + ".stderr")).write_text(result.stderr)
                shutil.copyfile(root / (label + ".exec"), receipt_dir / (label + ".exec"))
                (receipt_dir / (label + ".exit")).write_text(str(result.returncode))
                try:
                    compiles, _ = compiler_steps(records, cxc, root)
                    for name, step in compiles.items():
                        if step["sidecar"].is_file():
                            shutil.copyfile(step["sidecar"], receipt_dir / (label + "." + name + ".jsonl"))
                except AssertionError:
                    # Preserve raw process evidence even on a gate failure;
                    # never turn this diagnostic preservation into a pass.
                    pass

        def call(label, *options):
            # Deliberately NO --native, --native-strict, --strict or compiler
            # override on either command. Defaults are the user-facing contract.
            cmd = [args.strace, "-f", "-e", "trace=execve", "-s", "16384",
                   "-o", str(root / (label + ".exec")), str(cx), *options]
            result = subprocess.run(cmd, cwd=root, env=env, text=True,
                                    capture_output=True, timeout=180)
            records = exec_receipts((root / (label + ".exec")).read_text())
            preserve(label, records, result)
            assert records, (label, result)
            return result, records

        build, records = call("good-build", "build", "--offline", "--json", "-j1")
        assert build.returncode == 0, build
        doc = json.loads(build.stdout)
        report = doc.get("data", doc)
        assert report["nativeSafety"] == PROFILE, report
        assert report["compiler"]["engine"] == "native", report["compiler"]
        assert report["compiler"]["frontend"] == PROFILE["frontend"], report["compiler"]
        assert report["compiled"] == 2 and len(report["units"]) == 2, report
        assert len(report["outputs"]) == 1, report
        exe = absolute(next(iter(report["outputs"].values())), root)
        assert exe.read_bytes()[:4] == b"\x7fELF"
        units = {Path(u["source"]).name: u for u in report["units"]}
        assert set(units) == SOURCES, units
        accepted = require_good(records, cxc, root, exe, False, units)
        good_run, records = call("good-run", "run", "--offline")
        assert good_run.returncode == 42, good_run
        require_good(records, cxc, root, exe, True)

        original = (root / "a.cpp").read_bytes()
        assert exe.is_file()
        failures = {}
        for label, variant, code, line in (
            ("reject-uninitialized", "uninitialized.a.cpp", "CXN1003", 5),
            ("reject-unsupported", "unsupported.a.cpp", "CXN0001", 3),
        ):
            (root / "a.cpp").write_bytes((fixture / "changes" / variant).read_bytes())
            bad, records = call(label, "run", "--offline")
            assert bad.returncode not in (0, 42), bad
            failures[label] = require_bad(records, cxc, root, exe, bad, code, line)
            # Old successful output may remain, but has not run. Recover the
            # same path with real fresh compilation/linking before proceeding.
            (root / "a.cpp").write_bytes(original)
            repaired, records = call(label + "-recovered", "run", "--offline")
            assert repaired.returncode == 42, repaired
            require_good(records, cxc, root, exe, True)
        observation = {"nativeSafety": PROFILE, "nativeObjects": 2,
                       "actualIndependentLink": True, "externalCallClaimed": False,
                       "programExit": 42, "acceptedReports": accepted,
                       "failedUpdates": failures, "recoveredExit": 42}
        if receipt_dir:
            (receipt_dir / "observation.json").write_text(json.dumps(observation, indent=2))
        print(json.dumps(observation, ensure_ascii=False))


if __name__ == "__main__":
    main()
