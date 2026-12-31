#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Enumerate legal small dispatches and check rejection of inconsistent observations."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from native_schedule_evidence import verify_schedule, verify_selection


def walks(deps, jobs, done=frozenset(), active=frozenset(), history=()):
    """Enumerate linear extensions of starts and finishes, independent of the C++ priority queue."""
    if len(done) == len(deps):
        yield history
        return
    if len(active) < jobs:
        for i, needs in enumerate(deps):
            if i not in active and i not in done and set(needs) <= done:
                yield from walks(deps, jobs, done, active | {i}, history + ((i, "start"),))
    for i in sorted(active):
        yield from walks(deps, jobs, done | {i}, active - {i}, history + ((i, "finish"),))


def fixture(deps, jobs, events, tick=1):
    names = [str(i) for i in range(len(deps)-1)]
    keys = ["product/" + name for name in names] + ["link/" + names[-1]]
    actions = [{"id": keys[i], "needs": [keys[j] for j in need],
                "kind": keys[i].split("/")[0], "status": "succeeded"} for i, need in enumerate(deps)]
    graph = {"schema": "cx-package-action-graph/1", "order": keys[:-1], "target": "linux-x64",
             "actions": [dict(id=keys[i], package=name, needs=actions[i]["needs"][:])
                         for i, name in enumerate(names)], "roots": [keys[-2]], "status": "resolved",
             "request": "linux-x64/demo/-/default/cxc"}
    packages = {name: dict(dependencies=[names[j] for j in deps[i]], devDependencies=[],
                           buildDependencies=[], privateDependencies=[], role="target", path=name,
                           registry=None, config={"version": "0.1"}) for i, name in enumerate(names)}
    plan = dict(order=names, roots=names[-1:], packages=packages, host="linux-x64",
                target="linux-x64", blockers=[])
    active = peak = 0
    for ordinal, (i, phase) in enumerate(events, 1):
        actions[i][phase+"Ordinal"] = ordinal
        actions[i][phase+"Us"] = ordinal * tick
        active += 1 if phase == "start" else -1
        peak = max(active, peak)
    for i, need in enumerate(deps):
        actions[i]["readyUs"] = max((actions[j]["finishUs"] for j in need), default=0)
    count = len(keys)
    schedule = dict(schema="cx-native-package-schedule/1", status="succeeded", actions=actions,
                    plannedActions=count, started=count, succeeded=count, readyPops=count, readyPushes=count,
                    requestedJobs=jobs, effectiveJobs=min(count, jobs), workerLoops=min(count, jobs),
                    peakActive=peak, failed=0, skipped=0, elapsedUs=len(events)*tick, runtimeFailed=False,
                    failureOrdinal=None, failureObservedUs=None, dependencyEdges=sum(map(len, deps)))
    return dict(plan=plan, packageActionGraph=graph, nativeSchedule=schedule)


DIAMOND = ((), (0,), (0,), (1, 2), (3,))


class Schedule(unittest.TestCase):
    def test_all_small_interleavings(self):
        graphs = [((), (0,)), ((), (), (0, 1), (2,)), DIAMOND,
                  ((), (), (), (0, 1), (2, 3), (4,))]
        for deps in graphs:
            for jobs in (1, 2, 3, 8):
                cases = 0
                for events in walks(deps, jobs):
                    for tick in (0, 2):
                        data = fixture(deps, jobs, events, tick)
                        self.assertEqual(verify_schedule(data, jobs), len(deps))
                    cases += 1
                self.assertGreater(cases, 0)

    def test_ordinal_bijection_and_dependency_order(self):
        cases = list(walks(DIAMOND, 2))
        legal = set(cases)
        for events in cases:
            for i in range(len(events)-1):
                swapped = events[:i] + (events[i+1], events[i]) + events[i+2:]
                if swapped not in legal:
                    with self.subTest(history=swapped):
                        with self.assertRaises(ValueError):
                            verify_schedule(fixture(DIAMOND, 2, swapped, tick=0), 2)

    def test_corrupted_counts_and_rows(self):
        original = fixture(DIAMOND, 2, next(walks(DIAMOND, 2)))
        for key in ("failed", "started", "workerLoops", "effectiveJobs", "peakActive",
                    "readyPushes", "readyPops", "plannedActions", "dependencyEdges", "requestedJobs"):
            data = deepcopy(original)
            data["nativeSchedule"][key] += 1
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify_schedule(data, 2)
        for key, value in (("startOrdinal", 1), ("finishUs", 0), ("needs", []),
                           ("kind", "product"), ("status", "skipped"), ("readyUs", True)):
            data = deepcopy(original)
            data["nativeSchedule"]["actions"][-1][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify_schedule(data, 2)

    def test_plan_only_annotations_and_selector(self):
        build = fixture(DIAMOND, 2, next(walks(DIAMOND, 2)))
        preview = deepcopy(build["plan"])
        preview.update(request="linux-x64/demo/-/default/native-strict", requestedCompiler="cxc")
        preview["packageActionGraph"] = dict(build["packageActionGraph"], request=preview["request"])
        for package in preview["packages"].values():
            package.update(matchesLock=False, selectedVersion="0.1", reason="local")
        verify_selection(preview, build)
        wrong = deepcopy(preview)
        wrong["packages"]["1"]["config"]["version"] = "0.2"
        with self.assertRaises(ValueError):
            verify_selection(wrong, build)
        build["packageActionGraph"]["request"] = preview["request"]
        with self.assertRaises(ValueError):
            verify_selection(preview, build)


if __name__ == "__main__":
    unittest.main()
