#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Native primary module provider; no importer development."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, policy_ok, safety_report
from s15_native_sdk_layout import actual_sdk_report
from s15_native_sdk_trace import step, no_build_or_stale
from s17_native_provider_trace import MODULE, PACKAGE, provider_trace, reject_provider_publication
from s17_native_provider_observe import provider_observation
from s17_native_provider_witness import ProviderWitness

NEGATIVE = (
    ("private-export", 3, "Native module export cannot have internal linkage"),
    ("mismatched-name", 2, "native module provider name or primary interface does not match"),
    ("unproved-import", 3, "native module provider does not support imports (S18)"),
)


def exact_provider_diagnostic(output, source, line, message):
    names = [str(source), source.name]
    pattern = re.compile(r"(?:^|[ \t])(?:" + "|".join(re.escape(p) for p in names) +
                         r"):" + str(line) + r":[0-9]+(?::|[ \t])")
    return [row for row in output.splitlines()
            if (found := pattern.search(row)) and row[found.end():].strip() == message]


def accepted_provider_report(report, action, project, sdk_root, driver):
    assert report["providerOnly"] is True and report["status"] == "produced"
    assert report["compiled"] == 1 and report["cached"] == 0 and report["links"] == report["linkDetails"] == {}, report
    assert report["nativeSafety"] == {"scope": "native-runtime-scope-v1", "fullStrict": False, "frontend": "CXCfronted"}
    assert report["compiler"]["engine"] == "native"
    actual_sdk_report(report["compiler"]["nativeSdk"], sdk_root, driver)
    outputs = report["outputs"]
    assert set(outputs) == {"object", "bmi"}, outputs
    obj, bmi = absolute(outputs["object"], project), absolute(outputs["bmi"], project)
    assert obj == action["object"] and bmi == action["bmi"], (outputs, action)
    assert obj.parent == bmi.parent and obj.parent.parent.name == "native-provider"
    assert obj.is_relative_to(project) and bmi.is_relative_to(project)
    assert len(report["units"]) == 1, report["units"]
    unit = report["units"][0]
    assert unit["module"] == MODULE and absolute(unit["source"], project) == action["source"]
    assert absolute(unit["object"], project) == obj and absolute(unit["bmi"], project) == bmi
    fact = json.loads(action["facts"].read_text())
    assert report["nativeModuleProvider"] == fact, (report["nativeModuleProvider"], fact)
    sidecar = Path(str(obj) + ".native-safety.jsonl")
    policy, summary, diagnostics = safety_report(sidecar)
    assert policy_ok(policy, summary) and not diagnostics and summary["objectBytes"] == obj.stat().st_size, (policy, summary, diagnostics)
    assert type(summary.get("sdkHeaderInputs")) is int and summary["sdkHeaderInputs"] == 0, summary
    assert unit["nativeSafety"] == {"policy": policy, "summary": summary}, unit
    return obj, bmi, fact, sidecar


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path, help="genuine current installed SDK driver")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    cx, driver = args.cx.resolve(), args.cxc.resolve()
    sdk_root = driver.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s17-native-provider"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s17-native-provider-", dir=args.work) as tmp:
        project = Path(tmp).resolve()
        shutil.copytree(fixture, project, dirs_exist_ok=True)
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        work = []
        started = time.monotonic()
        witness_receipts = receipts / "ordinary-witness" if receipts else None
        if witness_receipts:
            witness_receipts.mkdir()
        witness = ProviderWitness(driver, project, sdk_root, env, args.strace, witness_receipts)

        def build(label):
            before = time.monotonic()
            result, records = step(label, args.strace, [cx, "build", "--offline", "--json", "-j1"],
                                   project, env, receipts)
            action = provider_trace(records, driver, project, sdk_root)
            work.append({"step": label, "nativeProviderCompiles": 1, "nativeInternalLinkInvocations": 0,
                         "appInvocations": 0, "elapsedSeconds": time.monotonic() - before})
            return result, action

        def inspect(label, bmi):
            before = time.monotonic()
            result, records = step(label, args.strace, [driver, "module", "inspect", "--bmi", bmi, "--json"],
                                   project, env, receipts)
            assert result.returncode == 0, result
            no_build_or_stale(records, project, PACKAGE)
            actions = [row["argv"] for row in records if absolute(row["exe"], project) == driver]
            assert len(actions) == 1 and actions[0][1:3] == ["module", "inspect"] and str(bmi) in actions[0]
            work.append({"step": label, "nativeBmiInspects": len(actions),
                         "elapsedSeconds": time.monotonic() - before})
            return json.loads(result.stdout)

        def accept(label, build_result, action, compile_witness=False):
            assert build_result.returncode == 0, build_result
            doc = json.loads(build_result.stdout)
            report = doc.get("data", doc)
            obj, bmi, fact, sidecar = accepted_provider_report(report, action, project, sdk_root, driver)
            readback = inspect(label + "-inspect", bmi)
            observed = provider_observation(fact, readback, action["source"], obj, bmi)
            if receipts:
                for name, path in (("provider.o", obj), ("provider.bmi", bmi),
                                   ("provider.json", action["facts"]), ("safety.jsonl", sidecar)):
                    shutil.copyfile(path, receipts / (label + "." + name))
            if compile_witness:
                witness.compile()
            actual = witness.link_run(label, obj)
            return {"producer": fact, "publicBmiInspection": readback, "binaryObjectObservation": observed,
                    "ordinaryObjectWitness": actual}, obj, bmi

        good, action = build("good-provider")
        accepted, obj, bmi = accept("good-provider", good, action, compile_witness=True)
        failures = {}
        restored = {}
        original = (project / "provider.cppm").read_bytes()
        parent = obj.parent.parent
        for case, line, expected in NEGATIVE:
            before_dirs = {p.name for p in parent.iterdir()}
            previous = {obj: obj.read_bytes(), bmi: bmi.read_bytes()}
            (project / "provider.cppm").write_bytes((fixture / "changes" / (case + ".cppm")).read_bytes())
            bad, action = build(case)
            assert bad.returncode != 0, bad
            matches = exact_provider_diagnostic(bad.stderr + "\n" + bad.stdout, action["source"], line, expected)
            assert matches, (case, bad.stderr, bad.stdout)
            reject_provider_publication(action)
            assert {p.name for p in parent.iterdir()} == before_dirs
            assert all(path.read_bytes() == data for path, data in previous.items())
            failures[case] = {"actualDiagnostic": matches, "newObjectAbsent": True, "newBmiAbsent": True,
                              "newFactsAbsent": True, "newProviderDirectoryAbsent": True,
                              "priorProviderUnchanged": True, "linkOrStaleExecution": False}
            (project / "provider.cppm").write_bytes(original)
            recovery, action = build(case + "-restored")
            result, obj, bmi = accept(case + "-restored", recovery, action)
            assert obj.parent.name not in before_dirs and obj.parent.parent == parent
            restored[case] = result
        output = {"providerOnly": True, "module": MODULE, "acceptedProvider": accepted,
                  "failedProviderUpdates": failures, "restoredProviders": restored,
                  "ordinaryObjectWitnessWork": witness.observation(),
                  "bmiImporterClaimed": False, "programExit": 42, "recoveredExit": 42,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(row.get(key, 0) for row in work)
                      for key in ("nativeProviderCompiles", "nativeBmiInspects",
                                  "nativeInternalLinkInvocations", "appInvocations")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
