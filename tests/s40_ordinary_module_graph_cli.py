#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check S40 project module actions against a new CXC scan and physical BMI inputs."""
import argparse
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", required=True, type=Path,
                        help="s40_native_cx_action_probe.py output with completed module actions")
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    parser.add_argument("--runner", type=Path, help="optional same-path Linux runner for CXC")
    parser.add_argument("--host-cxx", default="c++")
    parser.add_argument("--host-include", action="append", default=[], type=Path)
    parser.add_argument("--host-crypto", default="-lcrypto")
    args = parser.parse_args()
    probe = args.probe.resolve(strict=True)
    manifest = json.loads((probe / "inventory.json").read_text())
    compiler = args.compiler.resolve(strict=True)
    sdk = compiler.parent.parent
    target = args.directory.resolve()
    target.mkdir(parents=True, exist_ok=False)
    runner = [] if not args.runner else [str(args.runner.resolve(strict=True))]
    seen = set()
    for action in manifest["actions"]:
        if not action["provides"]:
            continue
        source = Path(action["source"]).resolve(strict=True)
        if source.name in seen:
            raise RuntimeError(f"repeated module source basename {source.name}")
        seen.add(source.name)
        flags = []
        options = iter(action["options"])
        for value in options:
            if value in ("-I", "-isystem"):
                flags += [value, str(Path(next(options)).resolve(strict=True))]
            elif value.startswith(("-I/", "-D")) or value in ("-Wall", "-Wextra", "-Wpedantic"):
                flags.append(value)
            else:
                raise RuntimeError(f"unsupported scan option {value}")
        ddi = target / (source.name + ".ddi")
        command = [*runner, str(compiler), "--backend=native", "--target=linux", "--compile-device=cpu",
                   f"-std=c++{action['edition']}", f"--sysroot={sdk / 'sysroot'}",
                   "--sdk-component=freestanding-runtime", "-ffreestanding", "-nostdinc", "-nostdinc++",
                   "-O0", *flags, "-fmodules-ts", "-E", "-fdeps-format=cxc-p1689r5",
                   f"-fdeps-file={ddi}", f"-fdeps-target={source.name}.o", "-x", "c++", str(source),
                   "-o", str(target / (source.name + ".ii"))]
        (target / (source.name + ".json")).write_text(json.dumps(command, indent=2) + "\n")
        subprocess.run(command, cwd=target, check=True, timeout=180)
    owners = [ROOT / "src" / (name + ".cpp") for name in
              ("cps_consumer", "system", "digest", "content_hash", "codec", "path_conversion")]
    includes = [f"-I{p.resolve(strict=True)}" for p in args.host_include]
    image = target / "verify"
    subprocess.run([args.host_cxx, "-std=c++23", "-O0", "-ffunction-sections", "-fdata-sections",
                    "-Isrc", "-Isupport", "-Ithird_party/include", *includes,
                    "tests/s40_ordinary_module_graph_unit.cpp", *owners, "-Wl,--gc-sections",
                    args.host_crypto, "-o", image], cwd=ROOT, check=True, timeout=300)
    subprocess.run([image, probe, target], cwd=target, check=True, timeout=90)


if __name__ == "__main__":
    run()
