#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer forwarding entry for CXC's built-in Cpp2 stage-zero build.

Standalone CX cppfront archives are retired. Source ownership, build rules,
receipts and installation live in CXC/sdk; normal users install a complete CX
and CXC toolchain. For a CX-driven build use CXC's internal cxc-cpp2 target or
sdk/bootstrap.py. This compatibility name performs no fetching or packaging.
"""
import argparse
from pathlib import Path
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cxc-source", type=Path, required=True, help="CXC source checkout containing sdk/frontends/cpp2")
    ap.add_argument("--prefix", type=Path, required=True, help="private complete CXC SDK staging prefix")
    ap.add_argument("--compiler", type=Path, required=True, help="CXC or the initial patched GNU cross seed")
    ap.add_argument("--host", choices=("linux", "windows"), required=True)
    ap.add_argument("--json", type=Path, help="new external CXC build receipt, outside the SDK")
    args = ap.parse_args()
    source = args.cxc_source.resolve(strict=True)
    builder = source / "sdk/cpp2_component.py"
    if not builder.is_file() or not (source / "sdk/frontends/cpp2/source.json").is_file():
        ap.error("choose a CXC checkout with its built-in Cpp2 source; see CXC/sdk/CPP2.md")
    command = [sys.executable, "-I", str(builder), "build", "--prefix", str(args.prefix.resolve(strict=True)),
               "--compiler", str(args.compiler.resolve(strict=True)), "--host", args.host]
    if args.json:
        command += ["--json", str(args.json.resolve())]
    return subprocess.call(command)


if __name__ == "__main__":
    raise SystemExit(main())
