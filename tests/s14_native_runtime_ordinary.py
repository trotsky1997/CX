#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explicit ordinary Native runtime semantics, not default Strict fallback."""
import json
from pathlib import Path
import shutil
import subprocess
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, flag_path, FORBIDDEN
from s11_native_machine_elf import ELF_HEADER, require, span
from s13_native_linker_observe import PROGRAM_HEADER, accepted_link_facts


def tls_template(data):
    """Observe the actual valid linked TLS template, never create/load it."""
    _, _, _, _, _, phoff, _, _, _, phentsize, phnum, _, _, _ = \
        ELF_HEADER.unpack(span(data, 0, ELF_HEADER.size, "runtime image header"))
    require(phentsize == PROGRAM_HEADER.size and phnum > 0, "invalid program header dimensions")
    rows = span(data, phoff, phnum * phentsize, "runtime program headers")
    tls = []
    for kind, flags, offset, vaddr, _, filesz, memsz, align in PROGRAM_HEADER.iter_unpack(rows):
        if kind != 7:  # PT_TLS
            continue
        initial = span(data, offset, filesz, "TLS initialization bytes")
        require(0 < filesz < memsz and align > 0 and align & (align - 1) == 0,
                "expected initialized and zero-fill TLS template")
        require((7).to_bytes(4, "little", signed=True) in initial, "TLS initialized value absent")
        tls.append({"fileBytes": filesz, "memoryBytes": memsz, "zeroFillBytes": memsz - filesz,
                    "alignment": align, "address": vaddr, "fileOffset": offset})
    require(len(tls) == 1, "expected one real PT_TLS template")
    return tls[0]


def ordinary_runtime(cxc, root, env, strace, receipt_dir=None):
    work = root / "ordinary-runtime-output"
    work.mkdir()
    source = root / "ordinary-native"
    observed = []
    results = {}
    started = time.monotonic()
    executables = {work / ("ordinary-" + name) for name in ("eh", "tls", "rtti")}

    def step(label, argv, expected, combined=False):
        trace = work / (label + ".exec")
        result = subprocess.run([strace, "-f", "-e", "trace=execve", "-s", "16384", "-o", str(trace),
                                 *map(str, argv)], cwd=root, env=env, text=True, capture_output=True, timeout=180)
        rows = exec_receipts(trace.read_text())
        if receipt_dir:
            shutil.copyfile(trace, receipt_dir / trace.name)
            for suffix, content in ((".stdout", result.stdout), (".stderr", result.stderr),
                                    (".exit", str(result.returncode))):
                (receipt_dir / (label + suffix)).write_text(content)
        assert result.returncode == expected and rows, (label, result, rows)
        for row in rows:
            exe = absolute(row["exe"], root)
            assert not FORBIDDEN.search(exe.name) and exe.name not in ("as", "llvm-as"), row
        commands = [r["argv"] for r in rows if absolute(r["exe"], root) == cxc]
        apps = [r for r in rows if absolute(r["exe"], root) in executables]
        assert len(commands) == int(combined) and len(apps) == int(not combined), rows
        observed.append({"step": label, "nativeCombinedCompileLinkInvocations": len(commands),
                         "appInvocations": len(apps)})
        return commands

    for name in ("eh", "tls", "rtti"):
        inp = source / (name + ".cpp")
        exe = work / ("ordinary-" + name)
        facts = work / (name + ".link.json")
        actual = step(name + "-native-compile-link",
            [cxc, inp, "--backend=native", "--compile-device=cpu", "--linker=cxclinker",
             "-std=c++26", "-nostdinc", "-nostdinc++", "-O0", "--link-facts", facts, "-o", exe],
            0, combined=True)
        cmd = actual[0]
        assert str(inp) in cmd and "--backend=native" in cmd and "--linker=cxclinker" in cmd, cmd
        assert "-c" not in cmd and "--strict" not in cmd and "-std=c++26" in cmd, cmd
        assert flag_path(cmd, "-o", root) == exe and flag_path(cmd, "--link-facts", root) == facts
        raw = json.loads(facts.read_text())
        data = exe.read_bytes()
        image = accepted_link_facts(raw, data, 0, 0)
        proof = raw["proof"]
        if name == "eh":
            assert proof["runtimeEhMembers"] > 0, proof
        elif name == "rtti":
            assert proof["runtimeRttiMembers"] > 0, proof
        elif name == "tls":
            image["tlsTemplate"] = tls_template(data)
            tls = image["tlsTemplate"]
            assert proof["runtimeTlsStartup"] is True and proof["runtimeTlsRelocations"] > 0, proof
            assert proof["runtimeTlsFileBytes"] == tls["fileBytes"] and proof["runtimeTlsMemoryBytes"] == tls["memoryBytes"], (proof, tls)
            assert proof["runtimeTlsBlockBytes"] >= tls["memoryBytes"], (proof, tls)
        if receipt_dir:
            shutil.copyfile(facts, receipt_dir / (name + ".native-link.json"))
        step(name + "-run", [exe], 42)
        results[name] = {"nativeLink": raw, "image": image, "programExit": 42}

    return {"ordinaryNative": True, "strictProofClaimed": False, "fallback": False,
            "runtimePrograms": results, "programExit": 42,
            "scope": "initial-thread TLS only; no arbitrary thread creation claim",
            "elapsedSeconds": time.monotonic() - started,
            "observedWork": {"steps": observed, **{key: sum(step[key] for step in observed)
                for key in ("nativeCombinedCompileLinkInvocations", "appInvocations")}}}
