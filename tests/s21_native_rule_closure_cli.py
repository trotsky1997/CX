#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual current Native lexical and integer Strict rule closure on a user project."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, language_rules_ok, policy_ok, safety_report, RULE_COUNTERS
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import actual_sdk_report, sdk_link_proof
from s15_native_sdk_trace import step
from s21_native_rule_closure_trace import closure_trace, PACKAGE

NEGATIVE = (
    ("conflicting-loans", "CX2001", 5),
    ("mutation-live-loan", "CX2008", 5),
    ("raw-pointer", "CX1003", 3),
    ("unknown", "CXN0001", 4),
    ("zero-divisor", "CX3004", 4),
    ("unknown-divisor", "CX3005", 3),
    ("definite-shift", "CX3006", 4),
    ("unknown-shift", "CX3007", 3),
    ("definite-overflow", "CX3009", 4),
    ("unknown-overflow", "CX3008", 3),
)


def actual_rule_rejection(report, source, code, line):
    assert "diagnostics" in report, report
    matches = [row for row in report["diagnostics"]
               if row.get("severity") == "error" and row.get("code") == code and
               row.get("source") is not None and absolute(row["source"], source.parent) == source and
               row.get("line") == line and type(row.get("column")) is int and row["column"] > 0 and
               isinstance(row.get("message"), str) and row["message"]]
    assert matches, (source, code, line, report)
    evidence = report["safety"]["nativeSafety"]
    assert evidence["policy"]["rulesScope"] == "native-language-rules-v1" and evidence["summary"]["accepted"] is False, evidence
    assert evidence["summary"]["errors"] == len(evidence["diagnostics"]), evidence
    assert all(type(evidence["summary"].get(k)) is int and evidence["summary"][k] >= 0 for k in RULE_COUNTERS), evidence
    assert evidence["summary"]["integerRuleChecks"] >= evidence["summary"]["integerRuleProved"], evidence
    assert any(row["code"] == code and absolute(row["file"], source.parent) == source and row["line"] == line
               for row in evidence["diagnostics"]), evidence
    return matches


def positive_rule_observation(policy, summary):
    assert policy_ok(policy, summary) and language_rules_ok(policy, summary), (policy, summary)
    assert summary["functions"] == 2 and summary["integerRuleFunctions"] > 0
    assert summary["integerRuleChecks"] >= 2 and summary["integerRuleChecks"] == summary["integerRuleProved"]
    assert summary["sharedLoanChecks"] == 2 and summary["exclusiveLoanChecks"] == 1
    assert summary["lexicalLoanEnds"] == 3 and summary["mutableAliasWrites"] >= 1
    assert summary["integerRuleWorkSteps"] > 0 and summary["integerRuleStateCells"] > 0
    return {k: summary[k] for k in RULE_COUNTERS}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", required=True, type=Path)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx, driver = args.cx.resolve(), args.cxc.resolve()
    sdk = driver.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s21-native-rule-closure"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s21-native-rule-closure-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        source = root / "main.cpp"
        original = source.read_bytes()
        actions = []
        started = time.monotonic()

        def run(label, command, accepted):
            before = time.monotonic()
            argv = [cx, command, "--offline", "-j1"]
            if command == "build" or not accepted:
                argv += ["--json"]
            result, rows = step(label, args.strace, argv, root, env, receipts)
            desired = 0 if command == "build" else 42
            assert (result.returncode == desired if accepted else result.returncode != 0), result
            trace = closure_trace(rows, driver, root, sdk, linked=accepted, executed=accepted and command == "run")
            actions.append({"step": label, "nativeCompiles": 1, "internalLinks": int(accepted),
                            "targetRuns": int(accepted and command == "run"),
                            "elapsedSeconds": time.monotonic() - before})
            return result, trace

        def admit(label, trace, report=None):
            obj = trace["object"]
            assert obj.read_bytes()[:4] == b"\x7fELF"
            policy, summary, diagnostics = safety_report(trace["acceptedSidecar"])
            assert not diagnostics and summary["objectBytes"] == obj.stat().st_size, summary
            work = positive_rule_observation(policy, summary)
            observed = {"policy": policy, "summary": summary, "ruleWork": work}
            if receipts:
                shutil.copyfile(trace["acceptedSidecar"], receipts / (label + ".safety.jsonl"))
            if report is not None:
                assert len(report["units"]) == 1 and report["compiled"] == 1 and report["cached"] == 0
                unit = report["units"][0]
                assert unit["nativeSafety"] == {"policy": policy, "summary": summary}
                assert absolute(unit["source"], root) == source and absolute(unit["object"], root) == obj
                actual_sdk_report(report["compiler"]["nativeSdk"], sdk, driver)
                app = absolute(next(iter(report["outputs"].values())), root)
                link = next(iter(report["linkDetails"].values()))["nativeLink"]
                observed["linkProof"] = accepted_link_facts(link, app.read_bytes(), 1, 0)
                sdk_link_proof(link, sdk, 0)
                return observed, app
            return observed

        built, trace = run("valid-build", "build", True)
        doc = json.loads(built.stdout)
        good, app = admit("valid-build", trace, doc.get("data", doc))
        _, trace = run("valid-run", "run", True)
        actual_run = admit("valid-run", trace)
        negatives, recovery = {}, {}
        for name, code, line in NEGATIVE:
            prior = app.read_bytes()
            source.write_bytes((fixture / "changes" / (name + ".cpp")).read_bytes())
            refused, action = run(name, "run", False)
            parsed = json.loads(refused.stdout)
            matches = actual_rule_rejection(parsed.get("data", parsed), source, code, line)
            assert not action["object"].exists() and not action["acceptedSidecar"].exists()
            assert prior == app.read_bytes()
            negatives[name] = {"actualDiagnostics": matches, "newObjectAbsent": True,
                               "newAcceptedSidecarAbsent": True, "priorAppUnchanged": True,
                               "staleExecution": False}
            source.write_bytes(original)
            _, trace = run(name + "-restored", "run", True)
            recovery[name] = admit(name + "-restored", trace)
        observed = {"accepted": good, "actualRun": actual_run, "rejected": negatives, "restored": recovery,
                    "elapsedSeconds": time.monotonic() - started,
                    "observedWork": {"steps": actions, **{k: sum(x[k] for x in actions)
                                     for k in ("nativeCompiles", "internalLinks", "targetRuns")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(observed, indent=2))
        print(json.dumps(observed, ensure_ascii=False))


if __name__ == "__main__":
    main()
