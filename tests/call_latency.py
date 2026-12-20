#!/usr/bin/env python3
"""Alternate two CX releases on new expressions over an identical Aurora project."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import statistics
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def measure(driver, root, family, index):
    actual = [255, index, 0, 128]
    expression = f"aurora::shrink2({{255,{index},0,255}},{{0,0,255,0}})"
    cmd = [
        driver, "call", expression, "-p", "image", "--compiler", family, "--evaluation",
        "both", "--sandbox", "--expect", json.dumps(actual), "--json",
    ]
    start = time.monotonic_ns()
    result = subprocess.run(cmd, cwd=root, capture_output=True, text=True, timeout=240)
    elapsed = (time.monotonic_ns() - start) / 1e6
    if result.returncode:
        raise RuntimeError(result.stderr[-2000:])
    row = json.loads(result.stdout)
    if row["actual"] != actual or row["constant"] != actual or not row["constantMatchesRuntime"]:
        raise RuntimeError("incorrect result")
    calls = sorted((c["usr"], c["signature"], c["expression"]) for c in row.get("calls", []))
    if family == "clang" and not calls:
        raise RuntimeError("missing direct-call evidence")
    return dict(ms=round(elapsed, 3), selection=hashlib.sha256(json.dumps(calls).encode()).hexdigest(),
                calls=len(calls), serializer=row.get("serializer", "general"),
                compiler=row["compiler"], actual=actual)


def compare(args, directory):
    binaries = {"before": args.baseline.resolve(strict=True), "after": args.cx.resolve(strict=True)}
    report = dict(format="cx-call-latency/1", runs=args.trials, scope="new expression per command, "
                  "runtime + constant evaluation, first compilation included, alternating order",
                  executables={k: digest(path) for k, path in binaries.items()}, compilers={})
    for family in ["gcc", "clang"]:
        folders = {}
        for label in binaries:
            folders[label] = directory / family / label
            shutil.copytree(ROOT / "examples/aurora", folders[label],
                            ignore=shutil.ignore_patterns(".cx", "cx.lock"))
        samples = []
        for i in range(args.trials):
            order = ["before", "after"] if i % 2 == 0 else ["after", "before"]
            pair = {label: measure(binaries[label], folders[label], family, i) for label in order}
            for key in ("selection", "actual", "compiler"):
                if pair["before"][key] != pair["after"][key]:
                    raise RuntimeError(f"{family} run {i} differs in {key}")
            samples.append(pair)
            print(family, i, pair["before"]["ms"], pair["after"]["ms"], flush=True)
        times = {label: statistics.median(x[label]["ms"] for x in samples) for label in binaries}
        ratio = times["before"] / times["after"]
        report["compilers"][family] = dict(medianMs=times, speedup=ratio, samples=samples)
        print(f"{family}: median latency ratio {ratio:.2f}x", flush=True)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--cx", type=Path, default=ROOT / "bin/cx")
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("-n", "--trials", type=int, choices=range(2, 31), default=6)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="cx-call-latency-") as folder:
        report = compare(args, Path(folder))
    with args.out.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")


if __name__ == "__main__":
    main()
