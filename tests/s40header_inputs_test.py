#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure offline checks. S40HEADER_RAW and S40HEADER_REPORT enable archive checks."""
from collections import defaultdict
import copy
import csv
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_inputs as h


def unit(key):
    return dict(id="tu/" + key + "/test.cpp", source="/src/test.cpp", sourceSha256="a"*64,
                cwd="/src", argv=["cxc"], object=key+".o", objectSha256="b"*64,
                diagnosticFacts=key+".diagnostics", diagnosticSha256="c"*64,
                dependencyFacts=key+".deps", dependencySha256="d"*64)


def dependency():
    def row(path, ino, size, digit):
        return dict(path=path, device=7, inode=ino, bytes=size, sha256=digit*64)
    inputs = [row("/src/test.cpp", 1, 8, "a"), row("/src/src/test.hpp", 2, 3, "c"),
              row("/src/src/x/../test.hpp", 2, 3, "c"), row("/sdk/usr/include/type_traits", 3, 3, "c")]
    probes = [{"path": "/src/src/absent.hpp", "opened": False}]
    probes += [{"path": item["path"], "opened": True} for item in inputs[1:]]
    return dict(source=inputs[0]["path"], inputs=inputs, inputIdentities=3, inputBytes=14,
                resourceEmbed=False, includeProbes=probes, probeAttempts=7)


class Tables:
    def __init__(self):
        self.rows = defaultdict(list)

    def add(self, name, *row):
        self.rows[name].append(row)


def sample():
    return h.Index(Tables(), "CX-X1", "/src", "/sdk", [])


class Inventory(unittest.TestCase):
    def test_shared_source_is_not_an_action_id(self):
        a, b = unit("p"), unit("q")
        self.assertEqual(len(h.jobs([a, b], [b, a], 2)), 2)
        for rows in ([a], [b, b], [a, unit("z")], [a, dict(b, object=a["object"])],
                     [a, dict(b, dependencyFacts=a["dependencyFacts"])], [a, dict(b, source="/src/wrong.cpp")]):
            with self.assertRaises(ValueError):
                h.jobs([a, b], rows, 2)

    def test_inodes_not_hashes_or_spellings(self):
        idx = sample()
        for i, package in enumerate(("p", "q")):
            idx.add(i, unit(package), dependency())
        stats = idx.finish()
        counts = stats["allInputs"]
        self.assertEqual((counts["physicalInputs"], counts["distinctInputPaths"], counts["aliasGroups"]), (3, 4, 1))
        self.assertEqual((counts["logicalBytes"], counts["repeatedLogicalBytes"]), (28, 14))
        self.assertEqual((counts["probeAttempts"], counts["lookupPaths"], counts["unopenedPaths"]), (14, 8, 2))
        self.assertEqual(stats["headers"]["headers"], 2)
        self.assertEqual(stats["headers"]["repeatedLogicalBytes"], 6)
        self.assertEqual([r[-1] for r in idx.tables.rows["headers"]], [[0, 1], [0, 1]])
        self.assertEqual(idx.tables.rows["aliases"][2][3], "/src/src/x/../test.hpp")
        self.assertEqual(stats["headerKinds"]["extensionless-header"]["headers"], 1)

    def test_primary_resources_and_modules_are_separate(self):
        for name, role in [("p.cppm", "module-source"), ("m.bmi", "bmi"), ("x.ipp", "text-fragment"),
                           ("x.cu", "text-fragment"), ("x.cpp", "text-fragment")]:
            self.assertEqual(h.input_kind(name, False, False), role)
        self.assertEqual(h.input_kind("p.cppm", True, False), "source")
        self.assertEqual(h.input_kind("raw.hpp", False, True), "resource")
        with self.assertRaises(ValueError):
            h.input_kind("unknown.dat", False, False)

    def test_inconsistent_facts_fail_closed(self):
        original = dependency()
        for modifications in (dict(inputIdentities=4), dict(inputBytes=17), dict(probeAttempts=3),
                              dict(resourceEmbed=True), dict(resourceEmbed=True, resourceInputs=[99]),
                              dict(resourceEmbed=True, resourceInputs=[True]), dict(source="/src/missing.cpp"),
                              dict(includeProbes=original["includeProbes"][:-1])):
            with self.assertRaises(ValueError):
                h.validate(dict(original, **modifications), "a"*64)
        for key, index, changes in [("inputs", 0, dict(sha256="0"*64)), ("inputs", 2, dict(bytes=4)),
                                    ("inputs", 2, dict(sha256="0"*64)), ("inputs", 1, dict(inode=True)),
                                    ("inputs", 3, dict(path="/src/src/test.hpp")),
                                    ("includeProbes", 0, dict(opened=True)), ("includeProbes", 1, dict(opened=1)),
                                    ("includeProbes", 0, dict(path="/src/src/test.hpp"))]:
            broken = copy.deepcopy(original)
            broken[key][index].update(changes)
            with self.assertRaises(ValueError):
                h.validate(broken, "a"*64)

    def test_inconsistent_generations_do_not_merge(self):
        for changes in [dict(sha256="e"*64), dict(inode=22)]:
            idx = sample()
            idx.add(0, unit("p"), dependency())
            second = dependency()
            second["inputs"][3].update(changes)
            with self.assertRaises(ValueError):
                idx.add(1, unit("q"), second)

    def test_anchor_and_incomplete_publish(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            fake = root/"raw/codex-project-v3/joint-w.json"
            fake.parent.mkdir(parents=True)
            fake.write_text('{"accepted":true}')
            with self.assertRaisesRegex(ValueError, "archive mismatch"):
                h.collect(root/"raw", root/"report")
            self.assertFalse((root/"report").exists())
            with self.assertRaises(ValueError):
                h.collect(root/"raw", root/"raw/subdir")
            with self.assertRaises(ValueError):
                h.fields([("inputs", 1), ("inputs", 2)])


@unittest.skipUnless(os.getenv("S40HEADER_RAW") and os.getenv("S40HEADER_REPORT"), "requires saved 6w evidence")
class Captured(unittest.TestCase):
    def test_archived_inputs_and_tables(self):
        arc = h.Archive(Path(os.environ["S40HEADER_RAW"]).resolve())
        out = Path(os.environ["S40HEADER_REPORT"])
        summary = json.loads((out/"summary.json").read_text())
        self.assertEqual(set(summary["tables"]), set(h.Tables.columns))
        for key, meta in summary["tables"].items():
            path = out/(key+".csv")
            h.read(path, meta["sha256"])
            with path.open("rb") as f:
                self.assertEqual(sum(1 for _ in f), meta["rows"]+1)
        with (out/"tu.csv").open() as f:
            units = list(csv.DictReader(f))
        with (out/"headers.csv").open() as f:
            headers = list(csv.DictReader(f))
        uses = defaultdict(set)
        with (out/"inputs.csv").open() as f:
            for row in csv.DictReader(f):
                if row["role"] in h.HEADER_KINDS:
                    uses[row["graph"], row["physical"]].add(int(row["tu"]))
        self.assertEqual(len(uses), len(headers))
        for row in headers:
            consumers = sorted(uses.pop((row["graph"], row["physical"])))
            self.assertEqual(consumers, json.loads(row["consumers"]))
            self.assertEqual(len(consumers), int(row["consumerCount"]))
        self.assertFalse(uses)
        for graph, actions, expected in (("CXC-N2", arc.n2(), (719, 719, 885, 422013, 471863623)),
                                         ("CX-X1", arc.x1(), (958, 933, 1378, 1427859, 1145882486))):
            rows = [r for r in units if r["graph"] == graph]
            stats = summary["graphs"][graph]
            self.assertEqual([r["dependencySha256"] for r in rows], [a["dependencySha256"] for a in actions])
            self.assertEqual((len(rows), len({r["source"] for r in rows}), stats["headers"]["headers"],
                              sum(int(r["lookupPaths"]) for r in rows), stats["headers"]["repeatedLogicalBytes"]), expected)
            first = actions[0]
            facts = arc.dependencies(first, stats["driver"])
            # A lost negative candidate is invisible to the physical-input
            # byte count. The independently pinned receipt still rejects it.
            negative = next(p for p in facts["includeProbes"] if not p["opened"])
            original = arc.path(first["dependencyFacts"]).read_bytes()
            token = json.dumps(negative, separators=(",", ":")).encode()
            self.assertEqual(original.count(token), 1)
            shorter = original.replace(token + b",", b"", 1)
            facts["includeProbes"].remove(negative)
            self.assertEqual(json.loads(shorter), facts)
            h.validate(facts, first["sourceSha256"])
            with tempfile.TemporaryDirectory() as d:
                copy_path = Path(d)/"short.json"
                copy_path.write_bytes(shorter)
                with self.assertRaises(ValueError):
                    h.read(copy_path, first["dependencySha256"])


if __name__ == "__main__":
    unittest.main()
