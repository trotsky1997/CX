#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Precompile the selected CX interfaces with hosted Clang and link a six-module consumer."""
import argparse
import json
from pathlib import Path
import subprocess

from s40_native_cx_action_probe import inventory
from s40_native_manifest_loader import ROOT, digest, require


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path, help="LLVM clang++ with C++23 module support")
    parser.add_argument("--probe", required=True, type=Path, help="Native action probe output")
    parser.add_argument("--network-include", required=True, type=Path, help="CXC SDK directory containing cxc/network.h")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    compiler = args.compiler.absolute()  # Preserve the clang++ driver name.
    network = args.network_include.resolve(strict=True)
    require((network / "cxc/network.h").is_file(), "missing network ABI declarations")
    out = args.output.resolve()
    out.mkdir()
    inventory_report = json.loads((args.probe / "inventory.json").read_bytes())
    packages = json.loads((args.probe / "packages.json").read_bytes())
    observed = {r["id"]: r for r in inventory_report["actions"] if r["provides"]}
    modules = inventory(ROOT, packages)
    modules = [r for r in modules if r["provides"]]
    require(len(modules) == len(observed) and modules, "empty or inconsistent module inventory")
    flags = ["-std=c++23", "-fprebuilt-module-path=" + str(out)]

    def run(label, command, expected=0):
        p = subprocess.run(command, capture_output=True, timeout=240, cwd=ROOT)
        (out / (label + ".json")).write_text(json.dumps({"argv": list(map(str, command)), "status": p.returncode,
            "stdout": p.stdout.decode(errors="replace"), "stderr": p.stderr.decode(errors="replace")}, indent=2) + "\n")
        require(p.returncode == expected, (label, p.returncode, p.stderr[:360]))
        print(label, p.returncode, flush=True)

    for row in modules:
        module, = row["provides"]
        require(row["sha256"] == observed[row["id"]]["sha256"], f"stale module {module}")
        run(module, [compiler, *flags, *row["options"], "-I", network, "--precompile",
                     row["source"], "-o", out / (module + ".pcm")])

    names = ("cx.core", "cx.net", "cx.http", "cx.async", "cx.app", "cx.regex")
    objects = []
    for name in names:
        obj = out / (name + ".o")
        run(name + "-object", [compiler, *flags, "-c", out / (name + ".pcm"), "-o", obj])
        objects.append(obj)
    source = out / "consume.cpp"
    source.write_text("".join(f"import {name};\n" for name in names) + """
int main() {
    int values[]={10,32};
    auto tail=cx::slice(values, 1, 1);
    auto first=cx::try_at(values, 0);
    return first && tail ? first->get()+(*tail)[0] : 1;
}
""")
    binary = out / "consume"
    run("link", [compiler, *flags, source, *objects, "-o", binary])
    run("run", [binary], 42)
    print("Hosted module consumer", digest(binary))


if __name__ == "__main__":
    main()
