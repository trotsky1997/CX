#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check canonical SDK target discoverability using a CX including the catalog change."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
args = parser.parse_args()
result = subprocess.run([str(args.cx.resolve()), "target", "list", "--json"],
                        capture_output=True, text=True, timeout=30, check=True)
rows = json.loads(result.stdout)
targets = {row["id"]: row for row in rows}
assert len(rows) == len(targets) == 12
assert targets["windows-x86-msvc"]["arch"] == "x86"
assert targets["windows-arm64-msvc"]["arch"] == "aarch64"
assert targets["windows-x64-msvc"]["abi"] == "msvc"
assert targets["windows-x64-gnu"]["abi"] == "gnu"
assert "wasm32-wasip1" in targets["wasm32-wasi"]["aliases"]
assert all("installed" in row and "execution" in row for row in rows)
if sys.platform.startswith("linux"):
    for name in ("windows-x86-msvc", "windows-arm64-msvc"):
        assert not targets[name]["installed"] and targets[name]["execution"] == "planning"
print("SDK target catalog CLI acceptance passed")
