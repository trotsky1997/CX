#!/usr/bin/env python3
"""Explicit local native Capnp test package acceptance, after fresh CX/SDK link."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

# Existing registered native tests; avoid duplicating prior direct fixture units.
PACKAGES = (
    "cx-native-capnp-tests",
    "cx-model-capnp-workflow-tests",
    "cx-native-capnp-wire-layout-test",
    "cx-native-capnp-model-field-numbering-test",
    "cx-native-capnp-split-rpc-module-test",
    "cx-native-capnp-split-rpc-refs-module-test",
)

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--workspace", type=Path, required=True,
                        help="Caller-owned isolated workspace containing actual sources and fresh lock")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--reserve-gib", type=float, default=3.5)
    parser.add_argument("--package", choices=PACKAGES, action="append",
                        help="Select unmet package(s); default all listed native scopes")
    args = parser.parse_args()
    cx, workspace, output = args.cx.resolve(), args.workspace.resolve(), args.out.resolve()
    if not cx.is_file() or not (workspace / "cx.toml").is_file() or not (workspace / "cx.lock").is_file():
        parser.error("Fresh CX and explicitly locked isolated workspace are required")
    output.mkdir(parents=True, exist_ok=True)
    reserve = int(args.reserve_gib * (1024 ** 3))
    if reserve < 0:
        parser.error("disk reserve must be nonnegative")
    selected = list(dict.fromkeys(args.package or PACKAGES))
    results = []
    for package in selected:
        free = min(shutil.disk_usage(workspace).free, shutil.disk_usage(output).free)
        if free < reserve:
            results.append({"package":package,"status":"blocked_disk_reserve","exitCode":None})
            continue
        log = output / (package + ".log")
        with log.open("wb") as stream:
            try:
                result = subprocess.run([str(cx), "--json", "test", "--locked", "-p", package,
                                         "-j2", "--offline"], cwd=workspace, stdout=stream,
                                        stderr=subprocess.STDOUT, timeout=1800, check=False)
                status = result.returncode
            except subprocess.TimeoutExpired:
                stream.write(b"Native test package invocation timed out\n")
                status = 124
        results.append({"package":package,"status":"exited","exitCode":status,"log":log.name})
        print(f"{package}: test exit={status} log={log.name}", flush=True)
    report = {"format":"cx-capnp-native-suite-acceptance/1","results":results,
              "actualInvocationsPassed":sum(row["exitCode"] == 0 for row in results),
              "totalRequested":len(selected)}
    (output/"native-suite.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    print(json.dumps(report),flush=True)
    return 0 if report["actualInvocationsPassed"] == report["totalRequested"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
