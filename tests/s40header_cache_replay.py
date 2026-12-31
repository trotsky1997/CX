#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Stream archived S40blood hot dependencies or the H1 census to the C++ differential."""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import subprocess


def require(ok, message):
    if not ok:
        raise ValueError(message)


def frame(out, data, digest, source):
    require(hashlib.sha256(data).hexdigest() == digest, "dependency SHA-256 changed")
    doc = json.loads(data)
    require(doc["source"] == source and doc["accepted"] is True, "wrong or rejected source")
    name = source.encode()
    out.write(f"{len(data)} {len(name)} {doc['cxxEdition']}\n".encode())
    out.write(name)
    out.write(data)


def hot(out, root):
    report = json.loads((root / "hot13.json").read_bytes())
    units = report["units"]
    work = report["incremental"]["cacheWork"]
    require(report["status"] == "reused" and report["compiled"] == 0
            and report["cached"] == len(units) > 0, "expected a complete hot receipt")
    reads = size = 0
    seen = set()
    for unit in units:
        path = Path(unit["dependencyReport"])
        require(path.is_absolute() and path.parent.name not in ("", ".", "..")
                and path.name.endswith(".dependencies.json") and path not in seen
                and unit["state"] == "reused", "bad warm action")
        seen.add(path)
        data = (root / "ws/.cx/native-dag" / path.parent.name / path.name).read_bytes()
        # Include module preflight in the validation volume. No claim about
        # worker scheduling or the order of interleaved filesystem reads.
        for _ in range(1 + int(unit["moduleScan"] is not None)):
            frame(out, data, unit["dependencySha256"], unit["source"])
            reads += 1
            size += len(data)
    require(reads == work["dependencyProofReads"] and size == work["dependencyProofBytes"],
            "read totals differ from the historical ledger")
    return {"reports": reads, "bytes": size, "projected": work["projectedProofs"]}


def census(out, root, graph):
    count = {"n2": 722, "x1": 958}[graph]
    size = 0
    driver = None
    for i in range(count):
        folder = root / f"{graph}-{i:04}"
        run = json.loads((folder / "run.json").read_bytes())
        if driver is None:
            driver = run["driver"]
        require(run["accepted"] is True and run["returncode"] == 0 and run["graph"] == graph
                and run["ordinal"] == i and driver and run["driver"] == driver, "mixed H1 input")
        with gzip.open(folder / "deps.json.gz", "rb") as fp:
            data = fp.read(8 * 1024 * 1024 + 1)
        require(len(data) <= 8 * 1024 * 1024, "oversized dependency report")
        frame(out, data, run["dependenciesSha256"], run["source"])
        size += len(data)
    return {"reports": count, "bytes": size}


def replay(program, label, feed, *args):
    # Different captures get separate maps and lifetimes.
    with subprocess.Popen([str(program.resolve())], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        with proc.stdin as out:
            expected = feed(out, *args)
            out.write(b"0 0 0\n")
        result = proc.stdout.read()
        require(proc.wait() == 0, f"{label} differential failed")
    actual = json.loads(result)
    require(all(actual[k] == v for k, v in expected.items()) and actual["reusable"] is False,
            "inconsistent observation counters")
    print(json.dumps({"graph": label, **actual}, sort_keys=True), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, required=True)
    parser.add_argument("--stage13", type=Path, help="contains hot13.json and ws/.cx/native-dag")
    parser.add_argument("--census", type=Path, help="contains the complete n2-* and x1-* H1 runs")
    args = parser.parse_args()
    if not (args.stage13 or args.census):
        parser.error("provide --stage13 or --census or both")
    if args.stage13:
        replay(args.program, "hot13", hot, args.stage13)
    if args.census:
        for graph in ("n2", "x1"):
            replay(args.program, graph, census, args.census, graph)


if __name__ == "__main__":
    main()
