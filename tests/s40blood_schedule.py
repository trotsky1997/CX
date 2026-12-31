#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate and replay bounded Native DAG transactions and real worker schedules."""
import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from random import Random
import subprocess
from tempfile import TemporaryDirectory


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def scenario(edges, jobs, failure, jitter):
    products = []
    remaining = set(range(len(edges)))
    for i, before in enumerate(edges):
        remaining.difference_update(before)
        products.append({"id": f"product/p{i}", "package": f"p{i}",
                         "needs": [f"product/p{p}" for p in before]})
    products.append({"id": "product/root", "package": "root",
                     "needs": [f"product/p{p}" for p in sorted(remaining)]})
    return {"graph": {"schema": "cx-package-action-graph/1", "status": "resolved",
                      "roots": ["product/root"], "order": [a["id"] for a in products],
                      "actions": products},
            "jobs": jobs, "failure": failure, "yields": jitter}


def generate(seed, bound, samples):
    rng = Random(seed)
    # a/b reserve, A/B stage bytes, e stage empty, x stage unclaimed,
    # c attempt commit and ! unwind. Raw staging ends at a commit attempt.
    for length in range(1, 4):
        for steps in product("abABexc!", repeat=length):
            ops = "".join(steps)
            if "!" not in ops[:-1] and "x" not in ops.partition("c")[2]:
                yield {"ops": ops}
    for n in range(bound + 1):
        # All forward-edge sets on numbered providers. Add one common
        # root over the sinks, and let the real scheduler append its link.
        for mask in range(1 << (n * (n - 1) // 2)):
            edges = [[p for p in range(i) if mask & (1 << (i * (i - 1) // 2 + p))]
                     for i in range(n)]
            for jobs, failure in product((1, 2, 3), range(-1, n + 2)):
                yield scenario(edges, jobs, failure, [rng.randrange(4) for _ in range(n + 2)])
    for _ in range(samples):
        n = rng.randrange(bound + 1, 13)
        edges = [[p for p in range(i) if rng.randrange(3) == 0] for i in range(n)]
        yield scenario(edges, rng.randrange(1, 5), rng.randrange(-1, n + 2),
                       [rng.randrange(12) for _ in range(n + 2)])


def check_transaction(ops, trace):
    declared, staged, visible, expected = set(), {}, False, []
    for op in ops:
        outcome = "ok"
        if op == "!":
            outcome = "abort"
        elif visible:
            outcome = "dag-artifact"
        elif op == "c":
            if declared and declared == staged.keys() and all(staged.values()):
                visible = True
            else:
                outcome = "dag-artifact"
        elif op == "x":
            staged["foreign"] = "unclaimed"
        else:
            key = "a" if op == "e" else op.lower()
            declared.add(key)
            if op in "ABe":
                staged[key] = "" if op == "e" else op
        expected.append({"outcome": outcome, "visible": visible})
    require(trace["steps"] == expected, "transaction transition")
    return staged if visible else None


def check_schedule(case, trace):
    inputs = case["graph"]["actions"] + [{"id": "link/root", "needs": ["product/root"]}]
    ids = [a["id"] for a in inputs]
    needs = [{ids.index(p) for p in a["needs"]} for a in inputs]
    count, failure = len(ids), case["failure"]
    children = [[i for i in range(count) if p in needs[i]] for p in range(count)]
    depth = [0] * count
    for v in reversed(range(count)):
        depth[v] = max((1 + depth[c] for c in children[v]), default=0)
    report = trace["report"]
    rows = report["actions"]
    budget = min(case["jobs"], count)
    require(report["schema"] == "cx-native-package-schedule/1" and
            len(rows) == count and report["effectiveJobs"] == budget and
            report["requestedJobs"] == case["jobs"] and report["workerLoops"] == budget and
            report["plannedActions"] == count and report["dependencyEdges"] == sum(map(len, needs))
            and report["runtimeFailed"] is False, "worker budget or graph size")
    require(trace["active"] == 0 and trace["caught"] == (failure >= 0), "unjoined or lost error")
    events = []
    for i, row in enumerate(rows):
        require(row["id"] == ids[i] and row["needs"] == inputs[i]["needs"] and
                row["kind"] == ids[i].split("/")[0], "changed graph")
        for phase in ("start", "finish"):
            ordinal, instant = row[phase + "Ordinal"], row[phase + "Us"]
            if row["status"] == "skipped":
                require(ordinal is None and instant is None, "skipped action ran")
            else:
                events.append((ordinal, i, phase, instant))
    ready = {i: 0 for i in range(count) if not needs[i]}
    active, complete, started = set(), set(), set()
    failed = failure_time = None
    peak = previous = 0
    for k, (ordinal, i, phase, instant) in enumerate(sorted(events), 1):
        require(ordinal == k and previous <= instant <= report["elapsedUs"], "invalid event order")
        previous = instant
        if phase == "start":
            require(failed is None, "started after cancellation")
            require(i in ready and i not in started and needs[i] <= complete, "missing prerequisite")
            selected = min(ready.keys() - started, key=lambda v: (-depth[v], -len(children[v]), v))
            require(i == selected and instant >= ready[i], "wrong ready choice")
            started.add(i)
            active.add(i)
            peak = max(peak, len(active))
            require(peak <= budget, "exceeded job limit")
        else:
            require(i in active, "finish without start")
            active.remove(i)
            require(rows[i]["status"] == ("failed" if i == failure else "succeeded"),
                    "unexpected action outcome")
            if i == failure:
                failed, failure_time = ordinal, instant
            else:
                complete.add(i)
                if failed is None:
                    for child in children[i]:
                        if needs[child] <= complete:
                            ready[child] = instant
    require(not active and peak == report["peakActive"] and (failed is not None) == (failure >= 0)
            and (failed or len(complete) == count), "unfinished schedule")
    require([a["readyUs"] for a in rows] == [ready.get(i) for i in range(count)] and
            report["readyPushes"] == len(ready) and report["readyPops"] == len(started),
            "incorrect readiness")
    require(report["status"] == ("failed" if failed else "succeeded") and
            report["failureOrdinal"] == failed and report["failureObservedUs"] == failure_time and
            report["failed"] == int(failed is not None) and report["succeeded"] == len(complete) and
            report["started"] == len(started) and report["skipped"] == count - len(started),
            "incorrect dispatch counters")
    entered, returned = set(), set()
    for event in trace["callbacks"]:
        i = abs(event) - 1
        if event > 0:
            require(i in started and i not in entered and needs[i] <= returned, "early callback")
            entered.add(i)
            require(len(entered - returned) <= budget, "excess callbacks")
        else:
            require(i in entered and i not in returned, "callback lifetime")
            returned.add(i)
    require(entered == returned == started, "lost callback")
    return None if failed else {str(i): name for i, name in enumerate(ids)}


def check(row):
    case, trace = row["input"], row["trace"]
    files = (check_transaction(case["ops"], trace) if "ops" in case else check_schedule(case, trace))
    require(row["pending"] is False, "leaked staging directory")
    require(row["published"] == files, "wrong publication")


def execute(command, directory, cases):
    with TemporaryDirectory(dir=directory) as scratch:
        root = Path(scratch).resolve()
        data, outputs = root / "actions.json", root / "out"
        data.write_text(json.dumps(cases))
        run = subprocess.run([*command, data, outputs], capture_output=True, timeout=180)
        lines = run.stdout.splitlines()
        if run.returncode or len(lines) != len(cases):
            idx = min(len(lines), len(cases) - 1)
            (directory / "uncompleted.json").write_text(json.dumps(cases[idx]))
            raise RuntimeError((run.returncode, idx, run.stderr[-1000:]))
        for i, (case, line) in enumerate(zip(cases, lines)):
            generation = outputs / str(i)
            physical = None
            if generation.exists() or generation.is_symlink():
                require(generation.is_dir() and not generation.is_symlink(), "invalid generation")
                physical = {}
                for p in generation.iterdir():
                    require(p.is_file() and not p.is_symlink(), "invalid staged product")
                    physical[p.name] = p.read_text()
            pending = outputs / (".pending-" + str(i))
            yield {"input": case, "trace": json.loads(line), "published": physical,
                   "pending": pending.exists() or pending.is_symlink()}


def smaller(case):
    if "ops" in case:
        ops = case["ops"]
        for i in range(len(ops)):
            if len(ops) > 1:
                yield {"ops": ops[:i] + ops[i + 1:]}
        return
    if case["jobs"] > 1:
        yield dict(case, jobs=1)
    if any(case["yields"]):
        yield dict(case, yields=[0] * len(case["yields"]))
    graph = case["graph"]
    ids = graph["order"]
    edges = [[ids.index(p) for p in a["needs"]] for a in graph["actions"][:-1]]
    for i in range(len(edges)):
        if i == case["failure"]:
            continue
        new = [[p - (p > i) for p in before if p != i] for j, before in enumerate(edges) if j != i]
        failure = case["failure"] - (case["failure"] > i)
        yield scenario(new, case["jobs"], failure, case["yields"][:i] + case["yields"][i + 1:])


def reduce_failure(command, output, row, reason, predicate=check):
    for _ in range(16):
        candidates = list(smaller(row["input"]))
        if not candidates:
            break
        for candidate in execute(command, output, candidates):
            try:
                predicate(candidate)
            except ValueError as exc:
                if str(exc) == reason:
                    row = candidate
                    break
        else:
            break
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--probe", type=Path, required=True)
    ap.add_argument("--runner", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--seed", type=int, default=4005)
    ap.add_argument("--bound", type=int, choices=(1, 2, 3, 4), default=3)
    ap.add_argument("--samples", type=int, choices=range(0, 257), metavar="0..256", default=32)
    ap.add_argument("--replay", type=Path, help="specific action object or saved counterexample")
    args = ap.parse_args()
    probe = args.probe.resolve(strict=True)
    command = ([args.runner.resolve(strict=True)] if args.runner else []) + [probe]
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    if args.replay:
        replay = json.loads(args.replay.read_text())
        cases = [replay.get("input", replay)]
    else:
        cases = list(generate(args.seed, args.bound, args.samples))
    origin = {"seed": args.seed, "bound": args.bound, "samples": args.samples,
              "probeSha256": sha256(probe.read_bytes()).hexdigest(),
              "replay": str(args.replay) if args.replay else None}
    (output / "settings.json").write_text(json.dumps(origin))
    stats = {"transactions": 0, "schedules": 0, "injectedFailures": 0, "peak": 0}
    with (output / "records.jsonl").open("w") as log:
        for row in execute(command, output, cases):
            log.write(json.dumps(row) + "\n")
            try:
                check(row)
            except ValueError as exc:
                reduced = reduce_failure(command, output, row, str(exc))
                (output / "counterexample.json").write_text(json.dumps(
                    {**origin, **reduced, "reason": str(exc), "original": row}, indent=2))
                raise
            if "ops" in row["input"]:
                stats["transactions"] += 1
            else:
                stats["schedules"] += 1
                stats["injectedFailures"] += int(row["trace"]["caught"])
                stats["peak"] = max(stats["peak"], row["trace"]["report"]["peakActive"])
    (output / "summary.json").write_text(json.dumps(stats))
    print(json.dumps(stats))


if __name__ == "__main__":
    main()
