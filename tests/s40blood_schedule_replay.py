#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Review a complete schedule recording and minimize a deliberately false property."""
import argparse
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
from s40blood_schedule import check, execute, generate, reduce_failure, require


def reject(row, edit):
    damaged = deepcopy(row)
    edit(damaged)
    try:
        check(damaged)
    except ValueError:
        return
    raise ValueError("changed evidence accepted")


def review(root, probe):
    settings = json.loads((root / "settings.json").read_bytes())
    require(settings["replay"] is None and settings["probeSha256"] == sha256(probe.read_bytes()).hexdigest(),
            "complete campaign and matching probe required")
    expected = generate(settings["seed"], settings["bound"], settings["samples"])
    rows = (root / "records.jsonl").read_bytes().splitlines()
    stats = {"transactions": 0, "schedules": 0, "injectedFailures": 0, "peak": 0}
    failed = committed = success = None
    drained = 0
    for case, line in zip(expected, rows, strict=True):
        row = json.loads(line)
        require(row["input"] == case, "recording belongs to a different action stream")
        check(row)
        if "ops" in case:
            stats["transactions"] += 1
            if row["published"] is not None:
                committed = row
        else:
            report = row["trace"]["report"]
            stats["schedules"] += 1
            stats["peak"] = max(stats["peak"], report["peakActive"])
            if row["trace"]["caught"]:
                failed = row
                stats["injectedFailures"] += 1
                if any((a["finishOrdinal"] or 0) > report["failureOrdinal"] for a in report["actions"]):
                    drained += 1
            else:
                success = row
    require(stats == json.loads((root / "summary.json").read_bytes()), "altered campaign summary")
    require(all((success, failed, committed)), "campaign lacks positive and negative cases")
    reject(committed, lambda r: r.update(pending=True))
    reject(committed, lambda r: r["trace"]["steps"].clear())
    reject(success, lambda r: r["trace"].update(active=1))
    reject(success, lambda r: r["trace"]["callbacks"].pop())
    reject(success, lambda r: r["trace"]["report"].update(peakActive=0))
    reject(success, lambda r: r["trace"]["report"]["actions"][-1].update(startOrdinal=1))
    reject(failed, lambda r: r["trace"]["report"].update(failureOrdinal=None))
    reject(failed, lambda r: r.update(published={"0": "unexpected"}))
    return {**stats, "drainedAfterFailure": drained, "rejectedEdits": 8}


def counterexample(command, output):
    # An exception *after* commit cannot roll back an already visible
    # generation. Demonstrate reduction without changing the product.
    reason = "abort always hides a generation"

    def hypothesis(row):
        check(row)
        require(not (row["input"]["ops"].endswith("!") and row["published"] is not None), reason)

    initial, = execute(command, output, [{"ops": "aaAAc!"}])
    check(initial)
    require(initial["published"] is not None, "expected a post-commit exception")
    reduced = reduce_failure(command, output, initial, reason, hypothesis)
    require(reduced["input"] == {"ops": "Ac!"}, "expected a three-operation counterexample")
    repeat, = execute(command, output, [reduced["input"]])
    require(reduced == repeat, "shortest transaction did not replay")
    (output / "post-commit.json").write_text(json.dumps(
        {**reduced, "falseHypothesis": reason, "original": initial}, indent=2))
    return reduced["input"]["ops"]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--records", type=Path, required=True)
    ap.add_argument("--probe", type=Path, required=True)
    ap.add_argument("--runner", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    args = ap.parse_args()
    probe = args.probe.resolve(strict=True)
    stats = review(args.records, probe)
    args.output.mkdir(parents=True, exist_ok=False)
    command = ([args.runner.resolve(strict=True)] if args.runner else []) + [probe]
    stats["reduced"] = counterexample(command, args.output)
    (args.output / "review.json").write_text(json.dumps(stats))
    print(json.dumps(stats))


if __name__ == "__main__":
    main()
