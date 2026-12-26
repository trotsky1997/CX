#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual installed SDK headers/runtime consumption and safe refusal dogfood."""
import argparse
import copy
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, flag_path, policy_ok, safety_report, same_link_objects
from s08_native_language_editions_cli import edition_steps
from s13_native_linker_observe import accepted_link_facts, executable_observation
from s15_native_sdk_layout import actual_sdk_report, sdk_link_proof, ARCHIVE, INCLUDE, MANIFEST, TARGET, write_descriptor
from s15_native_sdk_discovery_cli import sdk_commands
from s15_native_sdk_trace import no_build_or_stale, operations
from s16_native_sdk_install import install_sdk
from s16_native_sdk_trace import trace_observation, header_accesses, component_accesses

PACKAGE = "s16-native-sdk-consumption"
SOURCES = {"a.cpp", "main.cpp"}
STRICT_HEADERS = (INCLUDE / "cstdint", INCLUDE / "climits", INCLUDE / "stdint.h", INCLUDE / "limits.h")
ORDINARY_HEADERS = (INCLUDE / "cstring", INCLUDE / "cstddef", INCLUDE / "string.h", INCLUDE / "stddef.h",
                    *STRICT_HEADERS)
DIAGNOSTICS = {
    "missing-header": "native SDK header is missing, linked or not a bounded regular file: cstdint",
    "unsafe-archive": "native SDK runtime archive is missing, linked or not a bounded regular file",
    "mismatched-kind": "native SDK component kind mismatch: sysroot/usr/include/cstdint",
    "old-incomplete-layout": "native SDK files are missing required components",
}


def syscall_step(label, strace, argv, cwd, env, driver, receipts=None):
    trace = cwd / (label + ".exec")
    started = time.monotonic()
    result = subprocess.run([strace, "-f", "-yy", "-e", "trace=execve,open,openat,openat2",
                             "-s", "32768", "-o", str(trace), *map(str, argv)],
                            cwd=cwd, env=env, text=True, capture_output=True, timeout=180)
    text = trace.read_text()
    records = exec_receipts(text)
    assert records, (label, result)
    activity = trace_observation(text, driver, cwd)
    if receipts:
        shutil.copyfile(trace, receipts / trace.name)
        for suffix, content in ((".stdout", result.stdout), (".stderr", result.stderr),
                                (".exit", str(result.returncode))):
            (receipts / (label + suffix)).write_text(content)
    return result, records, activity, time.monotonic() - started


def sysroot_argument(argv, sdk_root):
    assert [arg for arg in argv if arg.startswith("--sysroot=")] == [f"--sysroot={sdk_root / 'sysroot'}"], argv


def default_good(records, activity, driver, project, exe, sdk_root, execute, report=None):
    compiles, links = edition_steps(records, driver, project, 26)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, project)
    counts = operations(records, project, PACKAGE)
    assert counts == {"nativeCompileInvocations": 2, "nativeInternalLinkInvocations": 1,
                      "appInvocations": int(execute)}, (counts, records)
    for row in activity:
        if row["mode"] in ("compile", "link"):
            sysroot_argument(row["argv"], sdk_root)
    physical = header_accesses(activity, sdk_root, STRICT_HEADERS)
    assert len(physical) == 2, physical
    archive_open = component_accesses(activity, sdk_root / ARCHIVE)
    units = {}
    for name, item in compiles.items():
        policy, summary, diagnostics = safety_report(item["sidecar"])
        assert policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        assert item["object"].read_bytes()[:4] == b"\x7fELF" and item["object"].stat().st_size == summary["objectBytes"]
        units[name] = {"policy": policy, "summary": summary}
    observed = {"actualHeaderOpens": physical, "actualArchiveOpen": archive_open,
                "units": units, "image": executable_observation(exe.read_bytes())}
    if report is not None:
        assert report["compiler"]["engine"] == "native" and report["compiled"] == 2
        observed["nativeSdk"] = actual_sdk_report(report["compiler"]["nativeSdk"], sdk_root, driver)
        detail = report["linkDetails"][PACKAGE]
        assert detail["status"] == "linked" and detail["inputs"] == 2 and detail["externalInputs"] == 0
        observed["nativeLink"] = detail["nativeLink"]
        accepted_link_facts(observed["nativeLink"], exe.read_bytes(), 1, 0)
        sdk_link_proof(observed["nativeLink"], sdk_root, 0)
    return observed


def reject(result, case):
    assert result.returncode != 0 and DIAGNOSTICS[case] in (result.stderr + "\n" + result.stdout), result


def ordinary_sdk_runtime(strace, driver, project, sdk_root, env, receipts=None):
    start = time.monotonic()
    work = project / "ordinary-result"
    work.mkdir()
    source = project / "ordinary-native/runtime.cpp"
    obj = work / "runtime.obj"
    exe = work / "runtime-app"
    facts = work / "runtime-link.json"
    sysroot = f"--sysroot={sdk_root / 'sysroot'}"
    base = [driver, "--backend=native", "--compile-device=cpu", "-std=c++26",
            "-nostdinc", "-nostdinc++", "-O0", sysroot]
    compile_, records, activity, compile_time = syscall_step("ordinary-compile", strace,
        [*base, "-x", "c++", "-c", source, "-o", obj], project, env, driver, receipts)
    assert compile_.returncode == 0 and obj.read_bytes()[:4] == b"\x7fELF", compile_
    compiles = [r for r in activity if r["mode"] == "compile"]
    assert len(compiles) == 1 and "--strict" not in compiles[0]["argv"]
    sysroot_argument(compiles[0]["argv"], sdk_root)
    physical = header_accesses(activity, sdk_root, ORDINARY_HEADERS)
    cwork = operations(records, project, exe.name)
    assert cwork == {"nativeCompileInvocations": 1, "nativeInternalLinkInvocations": 0, "appInvocations": 0}, cwork

    linked, records, activity, link_time = syscall_step("ordinary-link", strace,
        [driver, obj, "--backend=native", "--compile-device=cpu", "--linker=cxclinker",
         sysroot, "--link-facts", facts, "-o", exe], project, env, driver, receipts)
    assert linked.returncode == 0, linked
    links = [r for r in activity if r["mode"] == "link"]
    assert len(links) == 1 and flag_path(links[0]["argv"], "-o", project) == exe
    sysroot_argument(links[0]["argv"], sdk_root)
    archive = component_accesses(activity, sdk_root / ARCHIVE)
    link_report = json.loads(facts.read_text())
    image = accepted_link_facts(link_report, exe.read_bytes(), 1, 2)
    sdk_link_proof(link_report, sdk_root, 2)
    lwork = operations(records, project, exe.name)
    assert lwork == {"nativeCompileInvocations": 0, "nativeInternalLinkInvocations": 1, "appInvocations": 0}, lwork
    if receipts:
        shutil.copyfile(obj, receipts / obj.name)
        shutil.copyfile(facts, receipts / facts.name)
    run, records, _, run_time = syscall_step("ordinary-run", strace, [exe], project, env, driver, receipts)
    assert run.returncode == 42, run
    rwork = operations(records, project, exe.name)
    assert rwork == {"nativeCompileInvocations": 0, "nativeInternalLinkInvocations": 0, "appInvocations": 1}, rwork
    return {"ordinaryNative": True, "strictProofClaimed": False, "fallback": False,
            "actualHeaderOpens": physical, "actualArchiveOpen": archive, "nativeLink": link_report,
            "image": image, "programExit": 42,
            "elapsedSeconds": time.monotonic() - start,
            "actionElapsedSeconds": {"compile": compile_time, "link": link_time, "run": run_time},
            "observedWork": {key: cwork[key] + lwork[key] + rwork[key] for key in cwork}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path, help="genuine current Native producer")
    parser.add_argument("--installer", required=True, type=Path, help="actual stage SDK installer")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    cx, cxc, installer = args.cx.resolve(), args.cxc.resolve(), args.installer.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s16-native-sdk-consumption"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s16-native-sdk-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        project = root / "project"
        shutil.copytree(fixture, project)
        sdk_root = root / "installed-sdk"
        started = time.monotonic()
        install_receipts = receipts / "install" if receipts else None
        if install_receipts:
            install_receipts.mkdir()
        driver, original, install = install_sdk(
            installer, cxc, sdk_root, root, dict(os.environ), args.strace, install_receipts)
        original_manifest = (sdk_root / MANIFEST).read_bytes()
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        work = []

        def call(label, argv, expected_inspects):
            result, records, activity, elapsed = syscall_step(label, args.strace, argv, project, env, driver, receipts)
            seen, inspect = sdk_commands(records, driver, project, TARGET, expected_inspects)
            work.append({"step": label, "sdkInspectInvocations": len(inspect),
                         "selectedDriverInvocations": len(seen), "elapsedSeconds": elapsed, **operations(records, project, PACKAGE)})
            return result, records, activity

        def inspect(label):
            return call(label, [driver, "sdk", "inspect", "--root", sdk_root, "--target", TARGET, "--json"], 1)

        shown, records, _ = call("installed-show", [cx, "toolchain", "show", "--json", "--target", TARGET], 1)
        assert shown.returncode == 0, shown
        no_build_or_stale(records, project, PACKAGE)
        discovered = actual_sdk_report(json.loads(shown.stdout)["nativeSdk"], sdk_root, driver)
        built, records, activity = call("good-build", [cx, "build", "--offline", "--json", "-j1"], 1)
        assert built.returncode == 0, built
        doc = json.loads(built.stdout)
        report = doc.get("data", doc)
        assert len(report["outputs"]) == 1, report
        exe = absolute(next(iter(report["outputs"].values())), project)
        accepted = default_good(records, activity, driver, project, exe, sdk_root, False, report)
        run, records, activity = call("good-run", [cx, "run", "--offline"], 1)
        assert run.returncode == 42, run
        default_good(records, activity, driver, project, exe, sdk_root, True)

        failures = {}
        for case in DIAGNOSTICS:
            header = sdk_root / INCLUDE / "cstdint"
            archive = sdk_root / ARCHIVE
            held = root / "held-component"
            if case == "missing-header":
                header.rename(held)
            elif case == "unsafe-archive":
                archive.rename(held)
                archive.symlink_to(held)  # known actual owned archive, outside selected root
            else:
                changed = copy.deepcopy(original)
                if case == "mismatched-kind":
                    changed["files"]["sysroot/usr/include/cstdint"]["kind"] = "native-runtime-archive"
                else:
                    changed["files"] = {"bin/cxc": {"kind": "native-driver"}}
                write_descriptor(sdk_root, changed)

            bad, records, _ = inspect(case + "-direct")
            reject(bad, case)
            assert not bad.stdout.strip(), bad
            no_build_or_stale(records, project, PACKAGE)
            bad, records, _ = call(case + "-cx-run", [cx, "run", "--offline"], 1)
            reject(bad, case)
            no_build_or_stale(records, project, PACKAGE)
            failures[case] = {"actualProducerAndCxDiagnostic": DIAGNOSTICS[case],
                              "noCompileLinkOrStaleExec": True, "acceptedDiscovery": False}

            if case == "missing-header":
                held.rename(header)
            elif case == "unsafe-archive":
                archive.unlink()
                held.rename(archive)
            else:
                (sdk_root / MANIFEST).write_bytes(original_manifest)
            restored, records, activity = call(case + "-restored", [cx, "run", "--offline"], 1)
            assert restored.returncode == 42, restored
            default_good(records, activity, driver, project, exe, sdk_root, True)

        result = {"actualSdkInstall": install, "cxDiscoveredSdk": discovered,
                  "actualAcceptedBuild": accepted, "failedComponentUpdates": failures,
                  "programExit": 42, "recoveredExit": 42, "fallback": False,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(row[key] for row in work) for key in
                      ("sdkInspectInvocations", "selectedDriverInvocations", "nativeCompileInvocations",
                       "nativeInternalLinkInvocations", "appInvocations")}}}
        ordinary_receipts = receipts / "ordinary-native" if receipts else None
        if ordinary_receipts:
            ordinary_receipts.mkdir()
        result["ordinarySdkRuntime"] = ordinary_sdk_runtime(
            args.strace, driver, project, sdk_root, env, ordinary_receipts)
        result["completeElapsedSeconds"] = time.monotonic() - started
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(result, indent=2))
        print(json.dumps(result, ensure_ascii=False))


if __name__ == "__main__":
    main()
