#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual default Strict multi-object link and separate ordinary Native archive dogfood."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import (
    absolute, compiler_steps, exec_receipts, flag_path, policy_ok, same_link_objects, safety_report,
)
from s08_native_language_editions_cli import edition_steps
from s13_native_linker_observe import accepted_link_facts, executable_observation
from s13_native_linker_ordinary import ordinary_archive_link

PACKAGE = "s13-native-linker"
SOURCES = {"a.cpp", "main.cpp"}
COMPILE_PROFILE = {"scope": "native-runtime-scope-v1", "fullStrict": False,
                   "frontend": "CXCfronted"}


def default_link_detail(report):
    details = report["linkDetails"]
    assert isinstance(details, dict) and set(details) == {PACKAGE}, details
    detail = details[PACKAGE]
    assert detail["status"] == "linked" and detail["inputs"] == 2 and detail["externalInputs"] == 0, detail
    return detail["nativeLink"]


def require_good(records, cxc, root, exe, execute, report=None):
    compiles, links = edition_steps(records, cxc, root, 26)
    assert set(compiles) == SOURCES and len(links) == 1, (compiles, links)
    same_link_objects(links[0], compiles, root)
    link = links[0]["argv"]
    assert "--backend=native" in link and "--linker=cxclinker" in link, link
    assert flag_path(link, "--link-facts", root) != flag_path(link, "-o", root), link
    runs = [row for row in records if absolute(row["exe"], root) == exe or Path(row["exe"]).name == PACKAGE]
    assert len(runs) == int(execute), (runs, execute)
    actual_units = {}
    for name, step in compiles.items():
        policy, summary, diagnostics = safety_report(step["sidecar"])
        assert policy_ok(policy, summary) and not diagnostics, (name, policy, summary, diagnostics)
        assert step["object"].read_bytes()[:4] == b"\x7fELF" and step["object"].stat().st_size == summary["objectBytes"]
        actual_units[name] = {"policy": policy, "summary": summary}
    image = executable_observation(exe.read_bytes())
    if report is None:
        # CX's staged linker proof is private/transient. The actual run
        # still must invoke that proof mode and execute the resulting image.
        return {"image": image, "actualLinkProofRequested": True, "units": actual_units}
    units = {Path(u["source"]).name: u for u in report["units"]}
    assert set(units) == SOURCES and report["compiled"] == 2
    for name, step in compiles.items():
        unit = units[name]
        assert absolute(unit["source"], root) == step["source"] and absolute(unit["object"], root) == step["object"]
        assert not unit["cached"] and unit["nativeSafety"] == actual_units[name], unit
    actual = default_link_detail(report)
    observed = accepted_link_facts(actual, exe.read_bytes(), 0, 0)
    assert actual["proof"]["objects"] >= 2 and actual["proof"]["inputRelocationsChecked"] > 0, actual
    return {"image": observed, "actualLinkProofRequested": True, "nativeLink": actual, "units": actual_units}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--ar", default="ar")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    cx, cxc = args.cx.resolve(), args.cxc.resolve()
    archiver = shutil.which(args.ar)
    assert archiver, "explicit ordinary archive packer required"
    ar = Path(archiver).resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s13-native-linker"
    env = {**os.environ, "CX_CXC": str(cxc), "NO_COLOR": "1", "LC_ALL": "C"}
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s13-native-linker-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        started = time.monotonic()
        work = []

        def cx_step(label, *argv):
            trace = root / (label + ".exec")
            result = subprocess.run([args.strace, "-f", "-e", "trace=execve", "-s", "16384",
                                     "-o", str(trace), str(cx), *argv], cwd=root, env=env,
                                    text=True, capture_output=True, timeout=180)
            records = exec_receipts(trace.read_text())
            compiles, links = compiler_steps(records, cxc, root)
            assert records and not any(absolute(row["exe"], root) == ar for row in records), records
            work.append({"step": label, "nativeCompileInvocations": len(compiles),
                         "nativeInternalLinkInvocations": len(links),
                         "appInvocations": sum(Path(row["exe"]).name == PACKAGE for row in records)})
            if receipts:
                shutil.copyfile(trace, receipts / trace.name)
                for suffix, content in ((".stdout", result.stdout), (".stderr", result.stderr),
                                         (".exit", str(result.returncode))):
                    (receipts / (label + suffix)).write_text(content)
                for name, step in compiles.items():
                    if step["sidecar"].is_file():
                        shutil.copyfile(step["sidecar"], receipts / (label + "." + name + ".jsonl"))
                        if step["object"].is_file():
                            shutil.copyfile(step["object"], receipts / (label + "." + name + ".o"))
            return result, records

        build, records = cx_step("good-build", "build", "--offline", "--json", "-j1")
        assert build.returncode == 0, build
        doc = json.loads(build.stdout)
        report = doc.get("data", doc)
        assert report["nativeSafety"] == COMPILE_PROFILE and report["compiler"]["engine"] == "native", report
        assert len(report["outputs"]) == 1, report
        exe = absolute(next(iter(report["outputs"].values())), root)
        accepted = require_good(records, cxc, root, exe, False, report)
        run, records = cx_step("good-run", "run", "--offline")
        assert run.returncode == 42, run
        executed = require_good(records, cxc, root, exe, True)
        output = {"strictDefault": True, "compilePolicy": COMPILE_PROFILE,
                  "actualIndependentLink": True, "strictCrossTuClaimed": False,
                  "programExit": 42, "acceptedBuild": accepted, "executed": executed,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": work, **{key: sum(step[key] for step in work)
                      for key in ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}

        # This explicitly separate ordinary archive fixture is not a
        # retry after a failed Strict compile, nor an alternate CX mode.
        ordinary_receipts = receipts / "ordinary-native" if receipts else None
        if ordinary_receipts:
            ordinary_receipts.mkdir()
        output["ordinaryNativeArchive"] = ordinary_archive_link(
            cxc, ar, root, env, args.strace, ordinary_receipts)
        output["completeElapsedSeconds"] = time.monotonic() - started
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
