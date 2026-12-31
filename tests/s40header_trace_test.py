#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline H1 protocol, accounting and evidence failure cases."""

import csv
import gzip
import hashlib
import json
import os
import sys
import tempfile
import unittest
from copy import deepcopy
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_trace as cli
from s40header_trace_events import Walker
from s40header_trace_inputs import Baseline, bind_call, inflate
from s40header_trace_stats import Graph, Tables, cycles


def fixture():
    # Root A enters B, B enters C. A then reuses C via a second spelling skipped by pragma once.
    names = ["/src/a.cpp", "/src/b.h", "/src/c.h", "/src/alias.h"]
    inputs = [
        {"path": path, "device": 23, "inode": node, "bytes": 10, "sha256": str(node) * 64}
        for path, node in zip(names, (1, 2, 3, 3))
    ]
    probes = [{"path": p, "opened": True} for p in names[1:]]
    deps = {"inputs": inputs, "includeProbes": probes, "probeAttempts": 3, "source": names[0]}
    events = []
    counters = {"probes": 0, "images": 1, "bufferBytes": 10}

    def add(kind, frame, tokens, **extra):
        events.append(
            dict(
                event=kind,
                tu=1,
                frame=frame,
                sourceTokens=tokens,
                sourceTokenBytes=tokens * 3,
                expandedTokens=tokens * 2,
                expandedBytes=tokens * 5,
                **counters,
                **extra,
            )
        )

    def image(n):
        return {
            "path": names[n],
            "firstPath": names[min(n, 2)],
            "imageBytes": 10,
            "rawBytes": 10,
            "device": 23,
            "inode": inputs[n]["inode"],
            "sha256": inputs[n]["sha256"],
        }

    def include(owner, n, value):
        add(
            "request",
            owner,
            value,
            owner=names[owner],
            line=n,
            column=2,
            op="include",
            name=Path(names[n]).name,
            angle=False,
            next=False,
            expanded=False,
            searchIndex=-1,
        )
        counters.update(probes=n, images=min(n + 1, 3), bufferBytes=min(n + 1, 3) * 10)
        add(
            "candidate",
            owner,
            value,
            index=-1,
            path=names[n],
            group="relative",
            status="opened" if n < 3 else "cached",
            pathCached=False,
        )
        if n < 3:
            add("result", n, value, status="entered", system=False, **image(n))
        else:
            add("result", owner, value, status="once", **image(n))

    add("start", 0, 0, **image(0))
    include(0, 1, 2)
    include(1, 2, 3)
    add("pragma-once", 2, 4)
    add("leave", 2, 6, closedGuard=False)
    add("leave", 1, 8, closedGuard=True)
    include(0, 3, 9)
    add("end", 0, 11)
    return {"events": events, "eventCount": len(events), "unitCount": 1}, deps


def session(out, trace, deps):
    files = {}
    aliases = {}
    nodes = {}
    for i, r in enumerate(deps["inputs"]):
        aliases[i] = {"graph": "CXC-N2", "physical": r["inode"], "component": "src", "location": "private"}
        files["CXC-N2", str(r["inode"])] = {
            "bytes": 10,
            "sha256": r["sha256"],
            "roles": "header" if i else "source",
        }
        nodes[r["path"]] = r["inode"]
    b = SimpleNamespace(aliases=aliases, files=files, by_physical={k: (k[0], 23, int(k[1])) for k in files})
    with Tables(out) as tables:
        graph = Graph("n2", b, tables)
        graph.start(0, nodes)
        graph.totals.update(Walker(deps, graph).run(trace, deps))
        return graph.summarize()


class Traces(unittest.TestCase):
    def test_specific_stack_and_cost(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            summary = session(out, *fixture())
            self.assertEqual(summary["headers"]["expandedBytes"], 30)
            self.assertEqual(summary["physical"]["expandedBytes"], 55)
            self.assertEqual(summary["headers"]["entries"], 2)
            self.assertEqual(summary["headers"]["aliases"], 3)
            self.assertEqual(summary["headers"]["images"], 2)
            self.assertEqual(summary["topology"]["directPairs"], 3)
            self.assertEqual(summary["topology"]["enteredPairs"], 2)
            self.assertEqual(summary["topology"]["indirectEnteredPairs"], 1)
            self.assertEqual(len(summary["topology"]["longestPhysicalStack"]["stack"]), 3)
            with gzip.open(out / "frames.csv.gz", "rt") as f:
                frames = list(csv.DictReader(f))
            self.assertEqual([r["exclusiveExpandedBytes"] for r in frames], ["15", "15", "25"])
            with gzip.open(out / "requests.csv.gz", "rt") as f:
                requests = list(csv.DictReader(f))
            self.assertEqual(requests[-1]["status"], "once")
            self.assertNotEqual(requests[-1]["path"], requests[-1]["firstPath"])
            self.assertEqual(requests[-1]["target"], requests[-2]["target"])

    def test_unguarded_reentry_via_alias(self):
        trace, deps = fixture()
        events = trace["events"]
        events[12].update(frame=3, status="entered", system=False)
        # Close this new frame after a changed expansion, without allocating a new image.
        events.insert(
            13,
            dict(
                events[8],
                frame=3,
                sourceTokens=10,
                sourceTokenBytes=30,
                expandedTokens=20,
                expandedBytes=50,
                probes=3,
            ),
        )
        del events[7]  # remove pragma-once
        with tempfile.TemporaryDirectory() as tmp:
            summary = session(Path(tmp), trace, deps)
            self.assertEqual(summary["headers"]["withinCursorRepeats"], 1)
            self.assertEqual(summary["headers"]["withinCursorExpandedBytes"], 5)
            self.assertEqual(summary["headers"]["images"], 2)
            self.assertEqual(summary["headers"]["expandedBytes"], 35)
        # Restoring pragma-once makes the same entered result invalid.
        events.insert(7, fixture()[0]["events"][7])
        trace["eventCount"] += 1
        with tempfile.TemporaryDirectory() as tmp, self.assertRaisesRegex(ValueError, "pragma-once"):
            session(Path(tmp), trace, deps)

    def test_structural_corruption(self):
        for i, key, value in [
            (0, "frame", 1),
            (1, "owner", "/d"),
            (1, "line", False),
            (2, "status", "cached"),
            (2, "index", 3),
            (2, "probes", False),
            (2, "pathCached", True),
            (2, "path", "/src/c.h"),
            (3, "bufferBytes", 21),
            (4, "frame", 2),
            (5, "images", 4),
            (6, "sha256", "4" * 64),
            (6, "tu", 3),
            (7, "event", "end"),
            (8, "sourceTokens", 2),
            (8, "closedGuard", 1),
            (9, "frame", 0),
            (10, "op", "has-include"),
            (11, "status", "opened"),
            (11, "pathCached", True),
            (12, "firstPath", "/src/alias.h"),
            (12, "status", "guard"),
            (12, "inode", 4),
            (13, "event", "leave"),
        ]:
            with self.subTest(i=i, key=key), tempfile.TemporaryDirectory() as tmp:
                trace, deps = fixture()
                trace["events"][i][key] = value
                with self.assertRaises(ValueError):
                    session(Path(tmp), trace, deps)

    def test_unbound_flat_records(self):
        for mutation in ("aliases", "order", "lookups", "count", "bmi", "resource", "truncated", "duplicate"):
            with self.subTest(mutation=mutation), tempfile.TemporaryDirectory() as tmp:
                trace, deps = fixture()
                if mutation == "aliases":
                    deps["inputs"].append(dict(deps["inputs"][1], path="/other"))
                if mutation == "order":
                    deps["inputs"].reverse()
                if mutation == "lookups":
                    deps["includeProbes"][2]["opened"] = False
                if mutation == "count":
                    deps["probeAttempts"] += 1
                if mutation == "resource":
                    deps["resourceInputs"] = [1]
                if mutation == "bmi":
                    deps["inputs"][1]["path"] += "/test.bmi"
                if mutation == "truncated":
                    trace["events"].pop()
                if mutation == "duplicate":
                    trace["events"].append(trace["events"][1])
                with self.assertRaises(ValueError):
                    session(Path(tmp), trace, deps)

    def test_cycles(self):
        self.assertEqual(cycles([(1, 2), (2, 3), (3, 1), (3, 4), (4, 4), (4, 5), (5, 6)]), [[1, 2, 3], [4]])
        self.assertEqual(cycles((i, i + 1) for i in range(3000)), [])


class Envelope(unittest.TestCase):
    def test_no_implicit_partial_action_set(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "n2-0000").mkdir()
            with self.assertRaises(ValueError):
                cli.selection(d, False)
            self.assertEqual(len(cli.selection(d, True)[1]), 1679)
            (d / "x1-0958").mkdir()
            with self.assertRaises(ValueError):
                cli.selection(d, True)

    def test_compressed_hash_size_and_duplicate(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp) / "trace.json.gz"
            for raw in (b'{"event":0}', b'{"event":1,"event":0}'):
                d.write_bytes(gzip.compress(raw))
                correct = hashlib.sha256(raw).hexdigest()
                with self.assertRaises(ValueError):
                    inflate(d, "0" * 64)
                with self.assertRaises(ValueError):
                    inflate(d, correct, len(raw) + 1)
                if raw.count(b"event") == 1:
                    self.assertEqual(inflate(d, correct), {"event": 0})
                else:
                    with self.assertRaises(ValueError):
                        inflate(d, correct)


@unittest.skipUnless(os.environ.get("CX_S40HEADER_CAPTURE"), "requires optional captured actions")
class Captured(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cap = Path(os.environ["CX_S40HEADER_CAPTURE"])
        cls.baseline = Baseline(
            SimpleNamespace(
                original=cls.cap / "original.json",
                modules=cls.cap / "ordered.json",
                inventory=Path(os.environ["CX_S40HEADER_INVENTORY"]),
            )
        )
        cls.driver = "b6e21f14fef5c97efd4b0d9fed633447139cec4a59bd09f26947454fc3225a53"

    @classmethod
    def tearDownClass(cls):
        cls.baseline.close(True)

    def test_real_negative_modules(self):
        def check(r):
            return bind_call(r, self.baseline.expected["x1"][i], "x1", i, self.driver, self.baseline.module_args)

        for i in (186, 229, 282):
            path = f"x1-{i:04d}/run.json"
            good = json.loads((self.cap / "h1c-census" / path).read_bytes())
            bad = json.loads((self.cap / "h1c-unordered" / path).read_bytes())
            self.assertNotEqual(good["argv"], bad["argv"])
            check(good)
            with self.assertRaisesRegex(ValueError, "module order"):
                check(bad)
            for key in (
                "objectSha256",
                "diagnosticSha256",
                "driver",
                "sourceSha256",
                "identicalObject",
                "accepted",
                "ordinal",
                "rssKiB",
            ):
                with self.subTest(i=i, key=key), self.assertRaises(ValueError):
                    check(dict(good, **{key: False}))

    def test_split_alias_and_retargeted_input(self):
        d = self.cap / "h1c-census" / "n2-0000"
        r = json.loads((d / "run.json").read_bytes())
        sdk, out, target = bind_call(
            r, self.baseline.expected["n2"][0], "n2", 0, self.driver, self.baseline.module_args
        )
        deps = inflate(d / "deps.json.gz", r["dependenciesSha256"])
        inputs = [r for _, r in zip(deps["inputs"], self.baseline.inputs)]
        lookups = [r for _, r in zip(deps["includeProbes"], self.baseline.lookups)]
        from copy import copy

        def bind(data):
            b = copy(self.baseline)
            b.inputs = iter(inputs)
            b.lookups = iter(lookups)
            return b.bind("n2", 0, out, d, sdk, data)

        bind(deps)
        for field in ("path", "sha256", "inode", "device", "bytes"):
            changed = deepcopy(deps)
            e = changed["inputs"][1]
            e[field] += 1 if type(e[field]) is int else "X"
            with self.subTest(field=field), self.assertRaises(ValueError):
                bind(changed)
        changed = deepcopy(deps)
        changed["includeProbes"].reverse()
        with self.assertRaises(ValueError):
            bind(changed)
        for key in ("traceSha256", "diagnosticSha256", "dependenciesSha256"):
            with self.assertRaises(ValueError):
                cli.inputs.load_action(d, dict(r, **{key: "0" * 64}), target)


if __name__ == "__main__":
    unittest.main()
