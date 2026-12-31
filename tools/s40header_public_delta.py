#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explain a targeted repair after a full public probe run. Never merge admissions across compilers."""

import argparse
import sys
from pathlib import Path

if __package__:
    from . import s40header_public as p
else:
    import s40header_public as p


def report(directory, capture, summary_sha):
    summary = p.read(directory / "summary.json")
    p.require(p.digest(summary) == summary_sha, "unbound summary")
    data = p.doc(summary)
    receipt = p.read(capture / "capture.json")
    plan = p.read(capture / "plan.json")
    p.require(
        data["schema"] == "cx.s40header-public-check.v1"
        and data["reusable"] is False
        and data["captureSha256"] == p.digest(receipt)
        and p.doc(receipt)["planSha256"] == p.digest(plan),
        "unbound capture",
    )
    actions = p.read(directory / "actions.json")
    p.require(data["tables"]["actions.json"] == p.digest(actions), "changed actions")
    rows = p.doc(actions)
    p.require(
        [r["name"] for r in rows] == [r["name"] for r in p.doc(plan)["actions"]]
        and len(rows) == data["probes"]
        and [r["name"] for r in rows if not r["accepted"]] == data["failed"],
        "action drift",
    )
    return data, p.doc(plan)["inventory"]["files"], {r["name"]: r for r in rows}


def compare(base, next_run):
    old, a, old_rows = base
    new, b, new_rows = next_run
    p.require(
        not old["partial"] and a.keys() == b.keys() and sorted(old_rows) == p.select(a, None),
        "need complete prior action list and unchanged header names",
    )
    changed = {k for k in a if a[k] != b[k]}
    affected = {n for n, r in old_rows.items() if not r["accepted"] or changed.intersection(r["inputs"])}
    p.require(
        affected <= new_rows.keys() <= old_rows.keys() and new["accepted"] and not new["failed"],
        f"unverified or failed affected entries: {sorted(affected - new_rows.keys())}",
    )
    common = sorted(n for n in new_rows if old_rows[n]["accepted"])
    return {
        "schema": "cx.s40header-public-delta.v1",
        "reusable": False,
        "fullRerun": new["complete"],
        "drivers": [old["driverSha256"], new["driverSha256"]],
        "captures": [old["captureSha256"], new["captureSha256"]],
        "changedHeaders": sorted(changed),
        "initialFailures": old["failed"],
        "affected": sorted(affected),
        "fresh": sorted(new_rows),
        "notRerun": sorted(old_rows.keys() - new_rows.keys()),
        "directChanged": [n for n in common if old_rows[n]["direct"] != new_rows[n]["direct"]],
        "closureChanged": [n for n in common if old_rows[n]["inputs"] != new_rows[n]["inputs"]],
        "objectChanged": [n for n in common if old_rows[n]["objectSha256"] != new_rows[n]["objectSha256"]],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for phase in ("before", "after"):
        parser.add_argument("--" + phase, nargs=3, metavar=("REPORT", "CAPTURE", "SUMMARY_SHA256"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        baseline, candidate = [
            report(Path(d).resolve(), Path(c).resolve(), sha) for d, c, sha in (args.before, args.after)
        ]
        data = compare(baseline, candidate)
        with args.output.open("xb") as f:
            f.write(p.encode(data) + b"\n")
        print(len(data["affected"]), "affected", len(data["fresh"]), "tested", len(data["notRerun"]), "not rerun")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    sys.exit(main())
