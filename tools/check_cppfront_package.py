#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer forwarding entry to verify CXC's mandatory built-in Cpp2 inventory.

The former standalone archive installer is retired. This checks an existing
complete CXC SDK against its CXC source and primary SDK inventory; it never
extracts, installs or selects a separate frontend package.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cxc-source", type=Path, required=True, help="matching CXC source checkout")
    ap.add_argument("--prefix", type=Path, required=True, help="complete CXC SDK to verify")
    args = ap.parse_args()
    source = args.cxc_source.resolve(strict=True)
    prefix = args.prefix.resolve(strict=True)
    verifier = source / "sdk/cpp2_component.py"
    if not verifier.is_file():
        ap.error("choose a CXC checkout with sdk/cpp2_component.py")
    result = subprocess.run([sys.executable, "-I", str(verifier), "verify", "--prefix", str(prefix),
                             "--current"], capture_output=True, text=True)
    if result.returncode:
        sys.stderr.write(result.stderr)
        return result.returncode
    files = json.loads(result.stdout)
    sdk_file = prefix / "share/cxc/sdk.json"
    sdk = json.loads(sdk_file.read_bytes())
    if sdk.get("schema") != "cxc.sdk.v1" or not all(sdk.get("files", {}).get(name) == digest
                                                   for name, digest in files.items()):
        raise ValueError("the built-in Cpp2 inventory is not sealed by the primary CXC SDK")
    print(json.dumps(dict(format="cx-cxc-cpp2-inventory-check/1", provider="cxc", root=str(prefix),
                          files=len(files), sdkManifestSha256=hashlib.sha256(sdk_file.read_bytes()).hexdigest()),
                     sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
