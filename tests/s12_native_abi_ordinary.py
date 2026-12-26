#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explicit ordinary Native ABI interoperability witness (not Strict or fallback)."""
from pathlib import Path
import shutil
import subprocess
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, flag_path, FORBIDDEN
from s12_native_abi_elf import inspect_external_pair


def ordinary_native_pair(cxc, root, env, strace, receipt_dir=None):
    work = root / "ordinary-abi-output"
    work.mkdir()
    source = root / "ordinary-native"
    observed = []
    started = time.monotonic()
    executable = work / "ordinary-native-abi"

    def step(label, argv, returncode):
        trace = work / (label + ".exec")
        result = subprocess.run([strace, "-f", "-e", "trace=execve", "-s", "16384", "-o",
                                 str(trace), *map(str, argv)], cwd=root, env=env,
                                text=True, capture_output=True, timeout=180)
        records = exec_receipts(trace.read_text())
        if receipt_dir:
            for name, content in ((label + ".stdout", result.stdout), (label + ".stderr", result.stderr),
                                  (label + ".exit", str(result.returncode))):
                (receipt_dir / name).write_text(content)
            shutil.copyfile(trace, receipt_dir / trace.name)
        assert result.returncode == returncode and records, (label, result, records)
        for row in records:
            exe = absolute(row["exe"], root)
            assert not FORBIDDEN.search(exe.name) and exe.name not in ("as", "llvm-as"), row
        return records

    objects = {}
    for name in ("provider", "consumer"):
        obj = work / (name + ".o")
        inp = source / (name + ".cpp")
        args = [cxc, "--backend=native", "--compile-device=cpu", "-std=c++26",
                "-nostdinc", "-nostdinc++", "-O0", "-x", "c++", "-c", inp, "-o", obj]
        records = step("ordinary-" + name + "-compile", args, 0)
        commands = [r["argv"] for r in records if absolute(r["exe"], root) == cxc and "-c" in r["argv"]]
        assert len(commands) == 1, records
        cmd = commands[0]
        assert "--backend=native" in cmd and "-std=c++26" in cmd and "--strict" not in cmd
        assert flag_path(cmd, "-o", root) == obj and str(inp) in cmd and obj.is_file()
        assert not Path(str(obj) + ".native-safety.jsonl").exists()
        assert not any(absolute(r["exe"], root) == executable for r in records)
        objects[name] = obj
        observed.append({"step": name + "-compile", "nativeCompileInvocations": len(commands),
                         "nativeInternalLinkInvocations": 0, "appInvocations": 0})
        if receipt_dir:
            shutil.copyfile(obj, receipt_dir / ("ordinary-native-" + name + ".o"))

    identity = inspect_external_pair(objects["consumer"].read_bytes(), objects["provider"].read_bytes(),
                                     "_Z10abi_bridgeiiiiiiii")
    records = step("ordinary-native-link", [cxc, objects["provider"], objects["consumer"],
                   "--backend=native", "--compile-device=cpu", "--linker=cxclinker", "-o", executable], 0)
    links = [r["argv"] for r in records if absolute(r["exe"], root) == cxc
             and "--linker=cxclinker" in r["argv"]]
    assert len(links) == 1 and "--backend=native" in links[0] and "-c" not in links[0]
    assert {absolute(arg, root) for arg in links[0] if Path(arg).suffix == ".o"} == set(objects.values())
    assert flag_path(links[0], "-o", root) == executable and executable.read_bytes()[:4] == b"\x7fELF"
    assert not any(absolute(r["exe"], root) == executable for r in records)
    observed.append({"step": "internal-link", "nativeCompileInvocations": 0,
                     "nativeInternalLinkInvocations": len(links), "appInvocations": 0})

    records = step("ordinary-native-run", [executable], 42)
    runs = [r for r in records if absolute(r["exe"], root) == executable]
    assert len(runs) == 1, records
    assert not any(absolute(r["exe"], root) == cxc for r in records)
    observed.append({"step": "run", "nativeCompileInvocations": 0,
                     "nativeInternalLinkInvocations": 0, "appInvocations": len(runs)})
    return {"ordinaryNative": True, "strictProofClaimed": False, "fallback": False,
            "crossTuSymbolWitness": identity, "programExit": 42,
            "elapsedSeconds": time.monotonic() - started,
            "observedWork": {"steps": observed,
                **{key: sum(step[key] for step in observed) for key in
                   ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}
