#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay a completed X1 self-use run and reject inconsistent copies in memory."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import time

from s40_native_cx_self_use import run_self_use, verify_self_use
from native_bootstrap_evidence import EvidenceError, digest, read_json, regular, require


def mutations(report):
    """Each case names the exact replay invariant that must reject the edit."""
    steps = report["steps"]
    yield "driver", "warm: unbound command", {
        ("steps", "warm", "argv", 0): report["finalProduct"]}
    yield "workspace", "warm: unbound command", {
        ("steps", "warm", "cwd"): str(Path(steps["warm"]["cwd"]).parent)}
    yield "warm-compile", "self-use trace differs", {("steps", "warm", "nativeCompiles"): 1}
    yield "warm-trace", "warm: trace changed", {("steps", "warm", "traceSha256"): "0" * 64}
    yield "version-status", "unverified child status", {("steps", "warm-version", "exitCode"): 1}

    # Set BOTH snapshots to the same forgery. Comparing only before and
    # after would miss these two failures.
    before = report["beforeFailure"]
    for field, why in (("generationSha256", "pre-failure generation contents changed"),
                       ("receipts", "pre-failure cache copy changed")):
        key = next(iter(before[field]))
        yield field, why, {(boundary, field, key): "0" * 64
                           for boundary in ("beforeFailure", "afterFailure")}
    yield "false-success", "unverified child status", {("steps", "refused", "exitCode"): 0}
    yield "failed-publication", "failed compilation published artifacts", {
        ("afterFailure", "generations"): [*before["generations"], "unexpected"]}
    yield "cache-invalidated", "recovered: incremental proof changed", {
        ("steps", "recovered", "observed", "work", "reusedUnits"): 0}
    yield "unreported-relink", "main-changed: incremental proof changed", {
        ("steps", "main-changed", "observed", "work", "linkActions"): 0}
    yield "changed-restoration", "main-restored: incremental proof changed", {
        ("steps", "main-restored", "observed", "binarySha256"):
            steps["main-changed"]["observed"]["binarySha256"]}
    yield "missing-scan", "self-use trace differs", {
        ("steps", "module-private", "moduleScans"): steps["module-private"]["moduleScans"][:-1]}
    yield "missing-importer", "module-body: incremental proof changed", {
        ("steps", "module-body", "observed", "compiled"):
            [row for row in steps["module-body"]["observed"]["compiled"] if row[0] == "cx-regex"]}
    yield "unchanged-bmi", "module-body: incremental proof changed", {
        ("steps", "module-body", "observed", "moduleTransition", "cx.regex", "after"):
            steps["module-body"]["observed"]["moduleTransition"]["cx.regex"]["before"]}
    yield "wrong-exports", "module-public: incremental proof changed", {
        ("steps", "module-public", "observed", "moduleTransition", "cx.logging.filter", "exportedAfter"):
            steps["module-public"]["observed"]["moduleTransition"]["cx.logging.filter"]["exportedBefore"]}
    yield "unneeded-archive", "module-restored: incremental proof changed", {
        ("steps", "module-restored", "observed", "work", "archiveActions"): 1}
    yield "test-substitution", "project-test: unbound command", {
        ("steps", "project-test", "argv", 2): "--version"}
    yield "product-digest", "unexpected self-use step or summary", {("productTestSha256",): "0" * 64}
    yield "full-regeneration", "unexpected self-use step or summary", {("fullRegeneration",): True}
    yield "extra-step", "unexpected self-use step or summary", {("steps", "extra"): steps["warm"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for role in ("self-use", "cx-receipt", "cxc-receipt"):
        parser.add_argument("--" + role, type=Path, required=True)
    args = parser.parse_args()
    paths = [regular(path.absolute(), "receipt") for path in
             (args.self_use, args.cx_receipt, args.cxc_receipt)]
    original = [digest(path) for path in paths]
    start = time.monotonic_ns()
    accepted = verify_self_use(*paths)
    report, cold = map(read_json, paths[:2])
    rejected = []
    for label, reason, edits in mutations(report):
        altered = deepcopy(report)
        for keys, value in edits.items():
            parent = altered
            for key in keys[:-1]:
                parent = parent[key]
            parent[keys[-1]] = value
        require(altered != report, f"{label} did not change the record")
        try:
            run_self_use(cold, Path(cold["sourceRoot"]), Path(cold["seedCompiler"]), altered["jobs"],
                         paths[0].parent, lambda _: None, altered, replay=True)
        except EvidenceError as error:
            require(reason in str(error), f"{label} failed at a different check: {error}")
            rejected.append(label)
        else:
            raise AssertionError(f"accepted invalid evidence: {label}")
    require(len(set(rejected)) == len(rejected) and original == [digest(path) for path in paths],
            "repeated case or changed original receipts")
    print(json.dumps({"accepted": accepted, "rejected": rejected, "rejectionCases": len(rejected),
                      "receiptsSha256": original, "elapsedNs": time.monotonic_ns() - start}))


if __name__ == "__main__":
    main()
