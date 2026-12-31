#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the original bounded application and every existing compile-negative source on Native."""
import argparse
import json
from pathlib import Path
import subprocess

from core_bounded import ROOT, COMPILE_NEGATIVE_CASES, restricted_env
from s40_native_manifest_loader import digest, require


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sdk", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--buffers", action="store_true", help="include owning buffers and resource accounting")
    ap.add_argument("--runner", type=Path, help="optional launcher preserving absolute paths")
    args = ap.parse_args()
    sdk = args.sdk.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    driver = sdk / "bin/cxc"
    flags = [driver, "--backend=native", "--target=linux", "--compile-device=cpu", "-std=c++29",
             "--sysroot=" + str(sdk / "sysroot"), "--sdk-component=freestanding-runtime",
             "-ffreestanding", "-nostdinc", "-nostdinc++", "-O0", "-I", ROOT / "support"]

    def run(label, argv, expected=0):
        p = subprocess.run([*runner, *argv], cwd=out, capture_output=True, timeout=180,
                           env=None if runner else restricted_env([driver.parent]))
        (out / (label + ".json")).write_text(json.dumps({"argv": list(map(str, [*runner, *argv])),
            "status": p.returncode, "stdout": p.stdout.decode(errors="replace"),
            "stderr": p.stderr.decode(errors="replace")}, indent=2) + "\n")
        require(p.returncode == expected, (label, p.returncode, p.stderr[:500]))
        return p

    def program(name, expected, output):
        source = ROOT / "tests" / (name + ".cpp")
        obj = out / (name + ".o")
        dep = out / (name + ".dependencies.json")
        diag = out / (name + ".diagnostics.json")
        run(name + "-compile", [*flags, "--dependency-facts=" + str(dep), "--diagnostic-facts=" + str(diag),
                                "-c", source, "-o", obj])
        d = json.loads(dep.read_bytes())
        g = json.loads(diag.read_bytes())
        require(d["complete"] and g["complete"] and d["accepted"] and g["accepted"]
                and d["source"] == g["source"] == str(source) and d["safety"] == "ordinary-native"
                and d["target"] == "linux-x64" and d["cxxEdition"] == 29
                and d["objectBytes"] == obj.stat().st_size > 0 and g["diagnosticCount"] == 0, source)
        entered = {Path(item["path"]) for item in d["inputs"]}
        require(expected | {source} <= entered, (name, "missing inputs", expected - entered))
        require(all(p == source or p.is_relative_to(ROOT / "support")
                    or p.is_relative_to(sdk / "sysroot") for p in entered), "unexpected input")
        proof = out / (name + ".link.json")
        exe = out / name
        run(name + "-link", [*flags, "--linker=cxclinker", "--link-facts=" + str(proof), obj, "-o", exe])
        facts = json.loads(proof.read_bytes())["proof"]
        require(facts["accepted"] and facts["validatedInputs"] and facts["validatedImage"]
                and facts["linker"] == "cxclinker" and facts["executableBytes"] == exe.stat().st_size, name)
        result = run(name + "-execute", [exe])
        require(result.stdout == output and not result.stderr, (name, result.stdout, result.stderr))
        return digest(exe)

    components = sdk / "sysroot/usr/lib/cxc"
    include = components / "freestanding-headers/include"
    expected = {ROOT / "support/cx/safety.hpp", ROOT / "support/cx/core/bounded.hpp",
                include / "ranges", include / "type_traits", include / "utility",
                include / "cx/native_concepts.hpp", sdk / "sysroot/usr/include/cstddef"}
    programs = {"bounded": program("core_bounded_app", expected, b"bounded-app ok 153 8\n")}
    if args.buffers:
        memory = components / "freestanding-memory/include"
        buffers = {ROOT / "support/cx/core/buffer.hpp", memory / "memory_resource",
                   memory / "cx/native_allocator.hpp", include / "cx/native_span.hpp"}
        programs["buffer"] = program("core_buffer", buffers | {include / "cx/array.hpp"}, b"")
        programs["trace"] = program("core_buffer_resource_trace", buffers,
                                    b"origin_alloc=2 target_alloc=2 rejected=1 live_after_destroy=0\n")
    refused = {}
    for name, text in COMPILE_NEGATIVE_CASES:
        unit = out / (name + ".cpp")
        target = out / (name + ".o")
        diagnostics = out / (name + ".diagnostics.json")
        unit.write_text(text)
        run(name, [*flags, "--diagnostic-facts=" + str(diagnostics), "-c", unit, "-o", target], 1)
        record = json.loads(diagnostics.read_bytes())
        require(not target.exists() and record["complete"] and not record["accepted"]
                and record["source"] == str(unit) and record["diagnosticCount"] > 0
                and all(item["stage"] == "semantic" for item in record["diagnostics"]), name)
        refused[name] = digest(unit)
    require(len(refused) == len(COMPILE_NEGATIVE_CASES) > 0, "empty or duplicate negative case")
    report = {"driver": digest(driver), "programs": programs, "refused": refused}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    print("Native programs", list(programs), "and", len(refused), "compile refusals PASS")


if __name__ == "__main__":
    main()
