#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify an installed-SDK run of s40_native_cli_lists.sh (Linux x86-64)."""
import argparse
import json
from pathlib import Path
import re
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
CASES = ("cli-lists", "descriptor-lists", "nested-json", "byte-vector-equality", "cli-numbers",
         "cli-manifest", "cli-fields", "overrides", "target-catalog")
ROLES = {
    "arguments": {
        "_ZN2cx3cli7Catalog7commandERKSsS3_", "_ZN2cx3cli7Catalog8selectedERKSs",
        "_ZN2cx3cli7Command4findESt17basic_string_viewIcSt11char_traitsIcEE",
        "_ZN2cx3cli7Command4flagERKSsRbS3_", "_ZN2cx3cli7Command5parseERKSt6vectorISsSaISsEE",
        "_ZN2cx3cli7Command5valueERKSsNS0_14CliDestinationES3_", "_ZN2cx3cli7CommandC1ESsSs",
        "_ZNK2cx3cli5Field4typeEv", "_ZNK2cx3cli7Command5usageEv",
    },
    "formal_command": {"_ZN2cx6formal5entryERKSt6vectorISsSaISsEE"},
    "path_conversion": {"_ZN2cx4pathERKSs"},
    "project_machine": {"_ZN2cx4hostEv", "_ZN2cx7machineERKSs"},
}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    sysroot = (args.sdk / "sysroot").resolve(strict=True)
    work = args.directory.resolve(strict=True)
    require(not (work / "headers").exists(), "source overlay detected")
    demand = set()
    for name in ("main", *ROLES, *CASES):
        if name in CASES:
            source = (ROOT / "tests/cli_interpreter_overrides.cpp" if name == "overrides"
                      else ROOT / "tests/fixtures" / ("s40-native-" + name) / "main.cpp")
        else:
            source = ROOT / "src" / (name + ".cpp")
        obj = work / (name + ".o")
        dep = json.loads((work / (name + ".deps.json")).read_text())
        diag = json.loads((work / (name + ".diag.json")).read_text())
        for facts in (dep, diag):
            require(facts["accepted"] and facts["complete"] and facts["source"] == str(source)
                    and facts["target"] == "linux-x64", f"invalid facts for {name}")
        require(diag["diagnosticCount"] == 0 and dep["safety"] == "ordinary-native" and
                dep["cxxEdition"] == 29 and dep["objectBytes"] == obj.stat().st_size and
                dep["object"] == str(obj), f"wrong object or profile for {name}")
        with obj.open("rb") as stream:
            header = stream.read(20)
        require(header[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", header, 16) == (1, 62),
                f"invalid ELF object for {name}")
        paths = set()
        for row in dep["inputs"]:
            path = Path(row["path"]).resolve(strict=True)
            stat = path.stat()
            require(path.is_relative_to(ROOT) or path.is_relative_to(sysroot), f"foreign input {path}")
            require((stat.st_dev, stat.st_ino, stat.st_size) == (row["device"], row["inode"], row["bytes"]),
                    f"input changed since compilation: {path}")
            paths.add(path)
        require(source in paths and any(p.is_relative_to(sysroot) for p in paths), f"missing inputs for {name}")
        if name in CASES:
            proof = json.loads((work / (name + ".link.json")).read_text())["proof"]
            require(proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
                    and proof["target"] == "linux-x86_64" and proof["linker"] == "cxclinker"
                    and proof["sdkSysroot"] == str(sysroot) and proof["executableBytes"] == (work / name).stat().st_size,
                    f"link failed for {name}")
        else:
            symbols = subprocess.check_output(["readelf", "-Ws", obj], text=True)
            if name == "main":
                demand = set(re.findall(r"\bGLOBAL\s+DEFAULT\s+UND\s+(\S+)$", symbols, re.M))
                print("main", dep["objectBytes"], "bytes", len(paths), "inputs")
            else:
                defined = set(re.findall(r"\bFUNC\s+GLOBAL\s+DEFAULT\s+\d+\s+(\S+)$", symbols, re.M))
                require(defined & demand == ROLES[name], f"unexpected imported definitions for {name}")
    print(len(CASES), "linked cases,", sum(map(len, ROLES.values())), "main imports resolved by four providers")


if __name__ == "__main__":
    main()
