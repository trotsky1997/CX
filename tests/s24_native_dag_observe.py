#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent observations of real package scheduling and Native child intervals."""
from decimal import Decimal
from pathlib import Path
import re

from s01_native_first_dogfood_cli import exec_receipts, absolute, FORBIDDEN, flag_path

PRODUCT_NEEDS = {
    "product/core": set(),
    "product/left": {"product/core"},
    "product/right": {"product/core"},
    "product/app": {"product/left", "product/right"},
    "link/app": {"product/app"},
}
PARALLEL = {"left", "right"}


def observed_children(traces, cx, cxc, root):
    """strace -ff -ttt logs preserve each PID's actual exec/exit timestamps."""
    events = []
    for trace in traces:
        raw = trace.read_text()
        assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                       for line in raw.splitlines()), raw
        executions = exec_receipts(raw)
        if not executions:
            continue
        assert len(executions) == 1, (trace, executions)
        command = executions[0]
        exe = absolute(command["exe"], root)
        argv = command["argv"]
        assert not FORBIDDEN.search(exe.name), (exe, argv)
        start = re.search(r"(?m)^(\d+\.\d+)\s+execve\(", raw)
        exit_row = re.search(r"(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$", raw)
        assert start and exit_row, (trace, raw)
        event = {"exe": str(exe), "argv": argv, "start": start.group(1),
                 "end": exit_row.group(1), "exit": int(exit_row.group(2))}
        assert Decimal(event["end"]) >= Decimal(event["start"]), event
        if exe == cx:
            assert "--offline" in argv
            event["kind"] = "cx"
        elif exe == cxc:
            if "-c" in argv:
                assert "--backend=native" in argv and "--compile-device=cpu" in argv
                assert "--strict" not in argv and "--strict-program" not in argv
                sources = [absolute(a, root) for a in argv if a.endswith(".cpp")]
                assert len(sources) == 1 and sources[0].parent.parent == root, sources
                event["kind"] = "compile"
                event["package"] = sources[0].parent.name
                event["source"] = str(sources[0])
                event["output"] = str(flag_path(argv, "-o", root))
            elif "--linker=cxclinker" in argv:
                assert "--backend=native" in argv
                event["kind"] = "link"
                event["output"] = str(flag_path(argv, "-o", root))
                event["inputs"] = [str(absolute(a,root)) for a in argv if a.endswith((".o",".obj"))]
            else:
                assert any(x in argv for x in ("--version", "sdk")), argv
                event["kind"] = "query"
        else:
            # Only an actual linked application inside the isolated fixture
            # may be executed. Verify accepted report/exit separately below.
            assert exe.is_relative_to(root), (exe, argv)
            event["kind"] = "target"
        events.append(event)
    assert sum(e["kind"] == "cx" for e in events) == 1, events
    return sorted(events, key=lambda e: Decimal(e["start"]))


def overlap(events):
    """Maximum number of simultaneously active compiler processes."""
    endpoints = [(Decimal(e["start"]), 1) for e in events]
    endpoints += [(Decimal(e["end"]), -1) for e in events]
    active = peak = 0
    for _, change in sorted(endpoints):
        active += change
        assert active >= 0
        peak = max(peak, active)
    assert active == 0
    return peak


def actual_success(events, jobs, run):
    compiles = [e for e in events if e["kind"] == "compile"]
    links = [e for e in events if e["kind"] == "link"]
    targets = [e for e in events if e["kind"] == "target"]
    assert len(compiles) == 4 and len(links) == 1 and len(targets) == int(run), events
    by_package = {e["package"]:e for e in compiles}
    assert set(by_package) == {"core","left","right","app"}
    assert all(e["exit"] == 0 for e in compiles+links)
    for provider, consumer in (("core","left"),("core","right"),("left","app"),("right","app")):
        assert Decimal(by_package[provider]["end"]) <= Decimal(by_package[consumer]["start"]), events
    peak = overlap(compiles)
    assert 1 <= peak <= jobs, events
    if jobs == 2:
        assert peak == 2, events
        assert (max(Decimal(by_package[p]["start"]) for p in PARALLEL) <
                min(Decimal(by_package[p]["end"]) for p in PARALLEL)), events
    assert max(Decimal(e["end"]) for e in compiles) <= Decimal(links[0]["start"])
    assert set(links[0]["inputs"]) == {e["output"] for e in compiles}
    assert len(links[0]["inputs"]) == 4
    if targets:
        assert targets[0]["exit"] == 42 and Decimal(links[0]["end"]) <= Decimal(targets[0]["start"])
    return peak


def actual_failure(events, bad_package=None):
    compiles = [e for e in events if e["kind"] == "compile"]
    assert not any(e["kind"] in ("link","target") for e in events), events
    if bad_package is None:
        assert not compiles, events
    else:
        failed = [e for e in compiles if e["exit"] != 0]
        assert len(failed) == 1 and failed[0]["package"] == bad_package, events
        assert all(e["package"] != "app" for e in compiles), events
        if bad_package == "core":
            assert len(compiles) == 1, events
    return compiles


def schedule_observation(report, jobs, bad_package=None):
    assert report["schema"] == "cx-native-package-schedule/1"
    assert report["plannedActions"] == 5 and report["dependencyEdges"] == 5
    assert report["requestedJobs"] == jobs and 1 <= report["effectiveJobs"] <= jobs
    assert 1 <= report["peakActive"] <= report["effectiveJobs"]
    assert report["workerLoops"] >= 1 and report["elapsedUs"] >= 0
    assert report["readyPops"] == report["started"] and report["readyPushes"] >= report["readyPops"]
    assert report["runtimeFailed"] is False
    actions = {row["id"]:row for row in report["actions"]}
    assert len(report["actions"]) == len(actions) == 5 and actions.keys() == PRODUCT_NEEDS.keys()
    for key,row in actions.items():
        assert set(row["needs"]) == PRODUCT_NEEDS[key], row
        assert len(row["needs"]) == len(set(row["needs"]))
        assert row["kind"] == ("link" if key.startswith("link/") else "product")
        if row["status"] == "skipped":
            assert row["startUs"] is None and row["finishUs"] is None
            assert row["startOrdinal"] is None and row["finishOrdinal"] is None
        else:
            assert row["status"] in ("succeeded","failed")
            assert 0 <= row["readyUs"] <= row["startUs"] <= row["finishUs"] <= report["elapsedUs"]
            assert row["startOrdinal"] < row["finishOrdinal"]
            for prerequisite in row["needs"]:
                parent=actions[prerequisite]
                assert parent["status"]=="succeeded" and parent["finishOrdinal"] < row["startOrdinal"]
                assert parent["finishUs"] <= row["startUs"]
    counts = {state:sum(row["status"]==state for row in actions.values()) for state in ("succeeded","failed","skipped")}
    assert all(report[state]==count for state,count in counts.items())
    assert report["started"] == counts["succeeded"]+counts["failed"]
    if bad_package is None:
        assert report["status"] == "succeeded" and counts == {"succeeded":5,"failed":0,"skipped":0}
        assert report["failureObservedUs"] is None and report["failureOrdinal"] is None
        if jobs == 2:
            assert report["peakActive"] == 2
    else:
        assert report["status"] == "failed" and counts["failed"] == 1
        failed = actions["product/"+bad_package]
        assert failed["status"] == "failed"
        assert report["failureObservedUs"] == failed["finishUs"]
        assert report["failureOrdinal"] == failed["finishOrdinal"]
        assert actions["product/app"]["status"] == actions["link/app"]["status"] == "skipped"
        assert all(row["startOrdinal"] is None or row["startOrdinal"] < report["failureOrdinal"]
                   for row in actions.values())
        if bad_package == "core":
            assert counts == {"succeeded":0,"failed":1,"skipped":4}
    return actions
