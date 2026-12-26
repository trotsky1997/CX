#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual explicit Native SDK discovery, safe refusal and source-only CX dogfood."""
import argparse
import copy
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, flag_path, policy_ok, same_link_objects, safety_report
from s08_native_language_editions_cli import edition_steps
from s13_native_linker_observe import accepted_link_facts, executable_observation
from s15_native_sdk_layout import MANIFEST, TARGET, actual_sdk_report, sdk_link_proof, write_descriptor
from s15_native_sdk_trace import no_build_or_stale, operations, step
from s16_native_sdk_install import install_sdk

PACKAGE = "s15-native-sdk-discovery"
SOURCES = {"a.cpp", "main.cpp"}
COMPILE_PROFILE = {"scope": "native-runtime-scope-v1", "fullStrict": False, "frontend": "CXCfronted"}
WRONG_TARGET = "windows-x64-gnu"
DIAGNOSTICS = {
    "wrong-target": "unsupported Native SDK target: windows-x64-gnu",
    "missing-component": "native SDK files are missing required components",
    "mismatched-triple": "native SDK manifest triple mismatch",
    "unsafe-component-path": "native SDK manifest sysroot mismatch",
}


def sdk_commands(records, driver, root, target, expected=None):
    """Only the staged legitimate driver may execute; probe actual inspect flags."""
    seen = []
    matching = []
    for row in records:
        exe = absolute(row["exe"], root)
        argv = row["argv"]
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
        if exe != driver:
            continue
        seen.append(argv)
        if len(argv) >= 3 and argv[1:3] == ["sdk", "inspect"]:
            assert flag_path(argv, "--root", root) == driver.parent.parent, row
            assert "--target" in argv and argv[argv.index("--target") + 1] == target and "--json" in argv, row
            matching.append(argv)
    if expected is not None:
        assert len(matching) == expected, (matching, records)
    return seen, matching


def refuted(result, expected):
    assert result.returncode != 0 and expected in (result.stderr + "\n" + result.stdout), result
    return expected


def require_good(records, driver, root, exe, execute, sdk_root, report=None):
    compiles, links = edition_steps(records, driver, root, 26)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    assert flag_path(links[0]["argv"], "--link-facts", root) != flag_path(links[0]["argv"], "-o", root)
    counts = operations(records, root, PACKAGE)
    assert counts == {"nativeCompileInvocations": 2, "nativeInternalLinkInvocations": 1,
                      "appInvocations": int(execute)}, (counts, records)
    actual = {}
    for name, item in compiles.items():
        policy, summary, diagnostics = safety_report(item["sidecar"])
        assert policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        assert item["object"].read_bytes()[:4] == b"\x7fELF" and item["object"].stat().st_size == summary["objectBytes"]
        actual[name] = {"policy": policy, "summary": summary}
    output = {"units": actual, "image": executable_observation(exe.read_bytes())}
    if report is not None:
        assert report["nativeSafety"] == COMPILE_PROFILE and report["compiler"]["engine"] == "native", report
        output["nativeSdk"] = actual_sdk_report(report["compiler"]["nativeSdk"], sdk_root, driver)
        units = {Path(u["source"]).name: u for u in report["units"]}
        assert set(units) == SOURCES and report["compiled"] == 2, report
        for name, unit in units.items():
            item = compiles[name]
            assert absolute(unit["source"], root) == item["source"] and absolute(unit["object"], root) == item["object"]
            assert not unit["cached"] and unit["nativeSafety"] == actual[name], unit
        details = report["linkDetails"]
        assert isinstance(details, dict) and set(details) == {PACKAGE}, details
        detail = details[PACKAGE]
        assert detail["status"] == "linked" and detail["inputs"] == 2 and detail["externalInputs"] == 0, detail
        output["nativeLink"] = detail["nativeLink"]
        accepted_link_facts(output["nativeLink"], exe.read_bytes(), 1, 0)
        sdk_link_proof(output["nativeLink"], sdk_root, 0)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path,
                        help="actual current CXC executable; staged in an isolated fixture root")
    parser.add_argument("--installer", required=True, type=Path, help="actual current SDK installer")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    cx, cxc = args.cx.resolve(), args.cxc.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s15-native-sdk-discovery"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s15-native-sdk-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        project = root / "project"
        shutil.copytree(fixture, project)
        sdk_root = root / "sdk-prefix"
        install_receipts = receipts / "install" if receipts else None
        if install_receipts:
            install_receipts.mkdir()
        driver, original, install_report = install_sdk(
            args.installer.resolve(), cxc, sdk_root, root, dict(os.environ), args.strace, install_receipts)
        original_manifest = (sdk_root / MANIFEST).read_bytes()
        # A harmless existing directory owned by this isolated fixture:
        # the producer must refuse the component path before opening it.
        (root / "outside").mkdir()
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        work = []
        started = time.monotonic()

        def call(label, argv, target=TARGET, expected_inspects=None):
            result, records = step(label, args.strace, argv, project, env, receipts)
            seen, inspect = sdk_commands(records, driver, project, target, expected_inspects)
            counts = operations(records, project, PACKAGE)
            work.append({"step": label, "sdkInspectInvocations": len(inspect),
                         "selectedDriverInvocations": len(seen), **counts})
            return result, records

        def inspect(label, target=TARGET):
            return call(label, [driver, "sdk", "inspect", "--root", sdk_root,
                                "--target", target, "--json"], target, 1)

        def show(label, target=TARGET):
            return call(label, [cx, "toolchain", "show", "--json", "--target", target],
                        target, 1)

        direct, records = inspect("direct-good")
        assert direct.returncode == 0, direct
        no_build_or_stale(records, project, PACKAGE)
        direct_sdk = actual_sdk_report(json.loads(direct.stdout), sdk_root, driver)
        shown, records = show("cx-discovery-good")
        assert shown.returncode == 0, shown
        no_build_or_stale(records, project, PACKAGE)
        discovered = actual_sdk_report(json.loads(shown.stdout)["nativeSdk"], sdk_root, driver)

        build, records = call("good-build", [cx, "build", "--offline", "--json", "-j1"], TARGET, 1)
        assert build.returncode == 0, build
        doc = json.loads(build.stdout)
        report = doc.get("data", doc)
        assert len(report["outputs"]) == 1, report
        exe = absolute(next(iter(report["outputs"].values())), project)
        accepted = require_good(records, driver, project, exe, False, sdk_root, report)
        run, records = call("good-run", [cx, "run", "--offline"], TARGET, 1)
        assert run.returncode == 42, run
        require_good(records, driver, project, exe, True, sdk_root)

        failures = {}
        wrong, records = inspect("wrong-target-direct", WRONG_TARGET)
        failures["wrong-target"] = {"producerDiagnostic": refuted(wrong, DIAGNOSTICS["wrong-target"])}
        no_build_or_stale(records, project, PACKAGE)
        assert not wrong.stdout.strip(), wrong
        bad, records = call("wrong-target-cx-run", [cx, "run", "--offline", "--target", WRONG_TARGET], WRONG_TARGET, 0)
        failures["wrong-target"]["cxDiagnostic"] = refuted(
            bad, "cx[blocked] no native executor for windows-x64-gnu on linux-x64")
        no_build_or_stale(records, project, PACKAGE)
        failures["wrong-target"].update({"noCompileLinkOrStaleExec": True, "acceptedDiscovery": False})
        restored, records = call("wrong-target-restored", [cx, "run", "--offline"], TARGET, 1)
        assert restored.returncode == 42, restored
        require_good(records, driver, project, exe, True, sdk_root)

        for case in ("missing-component", "mismatched-triple", "unsafe-component-path"):
            variant = copy.deepcopy(original)
            if case == "missing-component":
                del variant["files"]["sysroot/usr/include/cstdint"]
            elif case == "mismatched-triple":
                variant["triple"] = "aarch64-pc-linux-gnu"
            else:
                variant["sysroot"] = "../outside"
            write_descriptor(sdk_root, variant)
            bad, records = inspect(case + "-direct")
            no_build_or_stale(records, project, PACKAGE)
            assert not bad.stdout.strip(), bad
            candidate = {"producerDiagnostic": refuted(bad, DIAGNOSTICS[case])}
            bad, records = call(case + "-cx-run", [cx, "run", "--offline"], TARGET, 1)
            no_build_or_stale(records, project, PACKAGE)
            candidate["cxDiagnostic"] = refuted(bad, DIAGNOSTICS[case])
            candidate.update({"noCompileLinkOrStaleExec": True, "acceptedDiscovery": False})
            failures[case] = candidate
            (sdk_root / MANIFEST).write_bytes(original_manifest)
            restored, records = call(case + "-restored", [cx, "run", "--offline"], TARGET, 1)
            assert restored.returncode == 42, restored
            require_good(records, driver, project, exe, True, sdk_root)

        rec = {"actualSdkInstall": install_report, "directSdk": direct_sdk, "cxDiscoveredSdk": discovered, "acceptedBuild": accepted,
               "failedDiscoveryUpdates": failures, "programExit": 42, "recoveredExit": 42,
               "noFallback": True, "sdkInstalled": True, "headersExplicitlyConsumed": False,
               "elapsedSeconds": time.monotonic() - started,
               "observedWork": {"steps": work, **{key: sum(row[key] for row in work) for key in
                   ("sdkInspectInvocations", "selectedDriverInvocations", "nativeCompileInvocations",
                    "nativeInternalLinkInvocations", "appInvocations")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(rec, indent=2))
        print(json.dumps(rec, ensure_ascii=False))


if __name__ == "__main__":
    main()
