#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Alternate trusted CX binaries while verifying the same pinned SDK."""
import argparse
from hashlib import file_digest
import json
from pathlib import Path
import statistics
import subprocess
import time


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--reference", type=Path, required=True)
    ap.add_argument("--sdk", type=Path, required=True)
    ap.add_argument("--sha256", required=True, help="trusted toolchain.json digest")
    ap.add_argument("--rounds", type=int, default=4)
    args = ap.parse_args()
    if not 1 <= args.rounds <= 100:
        ap.error("expected 1 to 100 rounds")
    tools = {"trial": args.cx.resolve(strict=True), "reference": args.reference.resolve(strict=True)}
    manifest = args.sdk.resolve(strict=True) / "toolchain.json"
    if digest(manifest) != args.sha256:
        ap.error("unexpected manifest SHA-256")
    count = len(json.loads(manifest.read_bytes())["files"])
    result = {"manifestSha256": args.sha256, "files": count, "rounds": args.rounds,
              "binarySha256": {name: digest(path) for name, path in tools.items()}, "runs": []}
    for iteration in range(args.rounds):
        for key in (list(tools) if iteration % 4 in (0, 3) else list(reversed(tools))):
            argv = [tools[key], "toolchain", "verify", manifest.parent, "--sha256", args.sha256, "--json"]
            t = time.perf_counter_ns()
            response = subprocess.run(argv, capture_output=True, check=True, timeout=1800)
            elapsed = time.perf_counter_ns() - t
            report = json.loads(response.stdout)
            if (not isinstance(report, list) or len(report) != 1
                    or report[0]["files"] != count or report[0]["id"] != args.sha256
                    or report[0]["verification"] != "all files"):
                raise ValueError("verification did not account for all SDK entries")
            result["runs"].append({"version": key, "milliseconds": elapsed/1e6})
    result["medianMS"] = {key: statistics.median(row["milliseconds"] for row in result["runs"]
                                                 if row["version"] == key) for key in tools}
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
