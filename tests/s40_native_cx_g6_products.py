#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Trace additional CX test packages built by the accepted ordinary X1 and N2."""
import argparse
import json
from pathlib import Path
import shutil
import tomllib

from s40_native_cx_bootstrap_attempt import traced_action
from s40_native_cx_self_use import measured_work
from native_bootstrap_evidence import (
    InputAudit, digest, dual_receipt, option, physical_elf, published_path,
    read_json, regular, require, shared_objects, trace_summary,
)


PROJECTS = {
    "cx-native-test-named-case-glob-test": ["tests/cx_test_named_case_glob.cpp"],
    "cx-native-test-tap-utf8-test": ["tests/cx_test_tap_skip_utf8.cpp", "support/cx/test/tap_report.cpp"],
    "cx-native-analyzer-phi-edge-test": ["tests/cxanalyzer_phi_edge_query.cpp", "support/cx/analyzer/phi_edge_query.cpp"],
}
SELF_USE = "cx-native-app-argument-contract-test"


def inventory(root):
    members = tomllib.loads((root / "cx.toml").read_text())["workspace"]["members"]
    cases = {}
    for name, directory in members.items():
        manifest = (root / directory / "cx.toml").resolve(strict=True)
        require(manifest.is_relative_to(root), f"out-of-workspace package {name}")
        entry = tomllib.loads(manifest.read_text())
        native = entry.get("native", {})
        if native.get("kind") != "test":
            continue
        role = "additional" if name in PROJECTS else "self-use" if name == SELF_USE else "not selected"
        cases[name] = {"manifest": str(manifest.relative_to(root)), "selection": role,
                       "label": native.get("label"), "modules": native.get("modules"),
                       "sources": native.get("sources", [])}
        if name in PROJECTS:
            require(entry["package"]["name"] == name and native["sources"] == PROJECTS[name] and
                    native["modules"] is False and native["label"] == "unit", f"changed contract: {name}")
    require(PROJECTS.keys() <= cases.keys() and SELF_USE in cases, "missing test target")
    return cases


def verify_project(root, source, driver, package, record):
    def same(path):
        relative = path.relative_to(root)
        require(path.read_bytes() == (source / relative).read_bytes(), f"source changed: {relative}")

    require(not record["timedOut"] and record["exitCode"] == record["tracedExitCode"] == 0,
            f"test invocation failed: {package}")
    for channel in ("stdout", "stderr"):
        require(digest(Path(record[channel])) == record[channel + "Sha256"], f"changed {channel}")
    report = read_json(record["stdout"])
    result = report["build"]
    expected = [str(root / s) for s in PROJECTS[package]]
    require(report["command"] == "test" and report["execution"] == "native" and
            report["target"] == "linux-x64" and (report["passed"], report["failed"], report["skipped"]) == (1, 0, 0)
            and result["plan"]["roots"] == [package] and result["bootstrapStage"] == "S40" and
            result["nativePackageMode"] == "ordinary-native" and result["compiler"]["driverSha256"] == digest(driver),
            f"test mode or selection differs: {package}")
    measured_work(result, len(expected), len(expected), 0, True)
    case = regular(result["outputs"][package], "test executable")
    detail = result["linkDetails"][package]
    require(case.parent.parent == root / ".cx/native-dag" and physical_elf(case, 2) > 0 and
            digest(case) == detail["outputSha256"], "changed executable")
    summary, compiles, links = trace_summary(record["trace"], record["argv"], root, driver)
    require(all(record[k] == v for k, v in summary.items()) and not summary["externalConnectAttempts"] and
            not summary["moduleScans"] and not summary["catalogProbes"] and len(links) == 1 and
            len(compiles) == len(expected) and all(r.get("exitCode") == 0 for r in compiles + links),
            "unexpected compiler or network activity")
    require(len(summary["unexpectedProcesses"]) == 1 and list(report["cases"]) == [package + "/unit"],
            "expected only the freshly linked executable after the build")
    child = summary["unexpectedProcesses"][0]
    unit_case = report["cases"][package + "/unit"]
    require(child["exe"] == str(case) and child["argv"] == [str(case)] and
            child.get("exitCode") == unit_case["status"] == 0 and
            child["cwd"] == unit_case["workingDirectory"] == str(root / "packages" / package),
            "actual test process or status differs")
    actions = {option(r["argv"], "-c"): r for r in compiles}
    require(set(actions) == set(expected) and [u["source"] for u in result["units"]] == expected,
            "source set differs from the authored manifest")
    sysroot = driver.parent.parent / "sysroot"
    audit = InputAudit([root, sysroot], "S40")
    rows = []
    for unit in result["units"]:
        call = actions[unit["source"]]
        argv = call["argv"]
        require(unit["package"] == package and unit["state"] == "compiled" and unit["mode"] == "ordinary-native" and
                argv[0] == str(driver) and option(argv, "-o") == unit["stagedObject"] and
                {"--backend=native", "--compile-device=cpu", "--target=linux", "--sdk-component=freestanding-runtime",
                 "-ffreestanding", "-nostdinc", "-nostdinc++"} <= set(argv) and
                "--strict" not in argv and f"--sysroot={sysroot}" in argv and not any(a.startswith("-DNDEBUG") for a in argv),
                "wrong compiler, mode or disabled assertions")
        row = dict(unit, argv=argv, cwd=call.get("cwd", str(root)), sourceSha256=digest(Path(unit["source"])),
                   dependencyFacts=unit["dependencyReport"], diagnosticFacts=unit["diagnosticReport"])
        require(published_path(row, option(argv, "--diagnostic-facts")) == Path(unit["diagnosticReport"]),
                "changed diagnostic report")
        audit.object(row, row["sourceSha256"])
        if unit["source"] == expected[0]:
            # All three authored tests express their checks with assert.
            headers = sysroot / "usr/lib/cxc/freestanding-output/include"
            inputs = {Path(item["path"]) for item in read_json(row["dependencyFacts"])["inputs"]}
            require({headers / "cassert", headers / "cx/native_assert.hpp"} <= inputs,
                    "test did not use the selected enabled assertion provider")
        rows.append(row)
    for path in audit.files:
        if path.is_relative_to(root):
            same(path)
    same(root / "cx.toml")
    same(root / "packages" / package / "cx.toml")
    command = links[0]["argv"]
    link = {"stagedOutput": option(command, "-o"), "output": str(case)}
    facts = published_path(link, option(command, "--link-facts"))
    data = read_json(facts)
    proof = data["proof"]
    require(command[0] == str(driver) and data == detail["nativeLink"] and
            [arg for arg in command if arg.endswith((".o", ".a"))] == [r["stagedObject"] for r in rows] and
            proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and
            proof["linker"] == "cxclinker" and proof["executableBytes"] == case.stat().st_size,
            "link inputs, image or proof differ")
    shared_objects(command, proof)
    return {"actions": rows, "link": links[0], "linkFacts": str(facts), "image": str(case),
            "imageSha256": detail["outputSha256"], "test": child, "case": unit_case,
            "passed": report["passed"], "failed": report["failed"], "skipped": report["skipped"]}


def project_command(x1, package):
    return [str(x1), "test", "--package", package, "--offline", "--json", "-j", "1", "--mode",
            "ordinary-native", "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device",
            "cpu", "--rebuild"]


def verify_products(report, cxc_path, cx_path):
    # The joint caller independently validates the linked N2 and X1. This
    # replay checks that these same products drove the additional test jobs.
    cx_path = Path(cx_path).resolve(strict=True)
    cxc_path = Path(cxc_path).resolve(strict=True)
    cold, n2 = read_json(cx_path), read_json(cxc_path)
    driver = regular(cold["seedCompiler"], "installed N2")
    x1 = regular(cold["nativeClosure"]["link"]["output"], "X1")
    require(report["schema"] == "cx.s40-g6-products.v1" and report["accepted"] and
            report["cxReceipt"] == str(cx_path) and report["cxcReceipt"] == str(cxc_path) and
            (report["stage"], report["mode"], report["target"], report["device"]) ==
            ("S40", "ordinary-native", "linux-x64", "cpu") and
            report["n2"] == str(driver) == n2["generation2"]["installedDriver"] and
            report["x1"] == str(x1) and report["x1Sha256"] == digest(x1) and
            report["n2Sha256"] == digest(driver) == n2["generation2"]["binarySha256"],
            "product identity or mode differs")
    root = Path(report["workspace"]).resolve(strict=True)
    source = Path(cold["sourceRoot"])
    require(root != source and inventory(root) == report["selection"] == inventory(source) and
            set(report["tests"]) == PROJECTS.keys(), "changed test selection")
    abi = read_json(cold["abiFile"])
    abi["libraries"] = {"c": abi["libraries"]["c"]}
    require(read_json(report["abiFile"]) == abi, "changed test ABI descriptor")
    for name, record in report["tests"].items():
        require(record["argv"] == project_command(x1, name) and record["cwd"] == str(root),
                f"wrong test invocation: {name}")
        expected = verify_project(root, source, driver, name, record)
        require(all(record[key] == value for key, value in expected.items()), f"wrong result: {name}")
    return True


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx-receipt", required=True, type=Path)
    p.add_argument("--cxc-receipt", required=True, type=Path)
    p.add_argument("--workspace", required=True, type=Path, help="fresh private CX source copy")
    p.add_argument("--receipts", required=True, type=Path)
    p.add_argument("--runner", type=Path)
    p.add_argument("--strace", default="strace")
    p.add_argument("--seccomp-bpf", action="store_true", help="filter traced syscalls in the Linux kernel")
    args = p.parse_args()
    root = args.workspace.resolve(strict=True)
    cold_path = args.cx_receipt.resolve(strict=True)
    n2_path = args.cxc_receipt.resolve(strict=True)
    cold, n2 = read_json(cold_path), read_json(n2_path)
    driver = regular(cold["seedCompiler"], "installed N2")
    source = Path(cold["sourceRoot"])
    out = args.receipts.resolve()
    require(root != source and not (root / ".cx").exists() and not (root / ".git").exists() and
            not out.is_relative_to(root) and not out.is_relative_to(driver.parent.parent), "need a clean workspace")
    require(cold["stage"] == "S40" and dual_receipt(n2, cold)["accepted"], "need verified N2 and X1")
    x1 = regular(cold["nativeClosure"]["link"]["output"], "X1")
    out.mkdir(parents=True)
    abi = read_json(cold["abiFile"])
    abi["libraries"] = {"c": abi["libraries"]["c"]}
    descriptor = out / "test-abi.json"
    descriptor.write_text(json.dumps(abi) + "\n")
    runner = [str(args.runner.resolve(strict=True))] if args.runner else []
    tracer = Path(shutil.which(args.strace) or args.strace).resolve(strict=True)
    action = traced_action(driver, descriptor, runner, tracer, out, 600, seccomp_bpf=args.seccomp_bpf)
    tests = inventory(root)
    result = {"schema": "cx.s40-g6-products.v1", "stage": "S40", "mode": "ordinary-native",
              "target": "linux-x64", "device": "cpu", "accepted": False,
              "cxReceipt": str(cold_path), "cxcReceipt": str(n2_path), "workspace": str(root),
              "x1": str(x1), "n2": str(driver), "abiFile": str(descriptor),
              "x1Sha256": digest(x1), "n2Sha256": digest(driver),
              "selection": tests, "tests": {}, "seccompBpf": args.seccomp_bpf}
    path = out / "products.json"
    try:
        for target in PROJECTS:
            cmd = project_command(x1, target)
            record, _ = action(target, cmd, root)
            result["tests"][target] = record
            record.update(verify_project(root, source, driver, target, record))
            path.write_text(json.dumps(result, indent=2) + "\n")
            print(target, record["nativeCompiles"], "compiles, 1 link, 1 passed", flush=True)
        verify_products(dict(result, accepted=True), n2_path, cold_path)
        result["accepted"] = True
    finally:
        path.write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
