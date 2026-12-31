#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the production ar writer and CXC CPU member selection with the same actual objects."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from s40_native_manifest_loader import ROOT, digest, require, verify_inputs
sys.path.insert(0, str(ROOT / "tools"))
from native_bootstrap_evidence import EvidenceError, native_archive_digest, physical_elf


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--objects", nargs="+", type=Path,
                        help="also archive actual production objects, in the given order")
    args = parser.parse_args()
    sdk = args.sdk.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    env = dict(os.environ, LC_ALL="C", NO_COLOR="1")
    if not runner:
        env["PATH"] = str(sdk / "bin")
    flags = [sdk / "bin/cxc", "--backend=native", "--target=linux", "--compile-device=cpu",
             "-std=c++29", "--sysroot=" + str(sdk / "sysroot"), "--sdk-component=freestanding-runtime",
             "-ffreestanding", "-nostdinc", "-nostdinc++", "-O0"]
    for path in ("src", "support", "third_party/include", "examples/core-next/compat"):
        flags.extend(("-I", ROOT / path))

    def run(label, *argv, expected=0):
        command = list(map(str, [*runner, *argv]))
        result = subprocess.run(command, cwd=out, env=env, capture_output=True, timeout=180)
        (out / (label + ".json")).write_text(json.dumps({"command": command, "exitCode": result.returncode,
            "stdout": result.stdout.decode(errors="replace"), "stderr": result.stderr.decode(errors="replace")}) + "\n")
        require(result.returncode == expected, (label, result.returncode, result.stderr[:300]))

    def compile_one(source):
        stem = source.stem
        obj, dep, diag = (out / (stem + suffix) for suffix in (".o", ".deps.json", ".diagnostics.json"))
        run(stem, *flags, "--dependency-facts=" + str(dep), "--diagnostic-facts=" + str(diag), "-c", source, "-o", obj)
        d, g = json.loads(dep.read_bytes()), json.loads(diag.read_bytes())
        require(d["accepted"] and d["complete"] and d["safety"] == "ordinary-native" and
                d["target"] == "linux-x64" and d["source"] == g["source"] == str(source) and
                d["object"] == str(obj) and d["objectBytes"] == physical_elf(obj, 1) and
                g["accepted"] and g["complete"] and not g["diagnosticCount"], source)
        verify_inputs(d)
        return obj

    def link(label, *inputs):
        binary = out / label
        facts = out / (label + ".link.json")
        run("link-" + label, *flags, "--linker=cxclinker", "--link-facts", facts, *inputs, "-o", binary)
        proof = json.loads(facts.read_bytes())["proof"]
        require(proof["accepted"] and proof["validatedImage"] and proof["validatedInputs"] and
                proof["linker"] == "cxclinker" and proof["executableBytes"] == physical_elf(binary, 2), label)
        return binary, proof

    entry = compile_one(ROOT / "tests/native_ordinary_archive_cli.cpp")
    path = compile_one(ROOT / "src/path_conversion.cpp")
    direct, first = link("direct", entry, path)
    members = [entry, path]
    archive = out / "objects.a"
    run("write", direct, archive, *members)
    original = native_archive_digest(archive, members)
    # A direct main also occurs in the archive. Selecting the first member
    # would duplicate main. Only the path conversion member is required.
    product, linked = link("from-archive", entry, archive)
    for field, delta in (("archiveInputs", 1), ("archiveMembersDecoded", 2), ("archiveMembersSelected", 1)):
        require(linked[field] == first[field] + delta, field)
    copy = out / "second.a"
    run("rewrite", product, copy, *members)
    require(native_archive_digest(copy, members) == original, "archive changed on relink")
    run("collision", product, archive, *members, expected=1)
    require(digest(archive) == original, "pre-existing archive changed")
    for label, inputs in (("empty", []), ("invalid", [entry, product]), ("missing", [entry, out / "missing.o"])):
        dest = out / (label + ".a")
        run(label, product, dest, *inputs, expected=1)
        require(not dest.exists(), "failure left a partial archive")
    for invalid in ([path, entry], [entry], [path]):
        try:
            native_archive_digest(copy, invalid)
        except EvidenceError:
            continue
        raise AssertionError("unexpected archive contents accepted")
    if args.objects:
        actual = [item.resolve(strict=True) for item in args.objects]
        production = out / "production.a"
        run("production", product, production, *actual)
        print("CX_NATIVE_PACKAGE_ARCHIVE", len(actual), native_archive_digest(production, actual))
    print("CX_NATIVE_ARCHIVE_PASS", original, "decoded=2 selected=1 refuses=7")


if __name__ == "__main__":
    main()
