#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the S40/S40blood inventory comparison without any builds."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import s40header_entry as entry


def header(paths, consumers, size=10):
    return dict(aliases=set(paths), consumers=set(consumers), size=size)


class Alignment(unittest.TestCase):
    def test_alias_overlap_not_hash_or_inode(self):
        prior = header(["a", "x/../a"], ["one"])
        renamed = header(["x/../a"], ["two"])
        unrelated = header(["z"], ["one"])
        self.assertEqual(list(entry.pair([prior], [renamed])), [(prior, renamed)])
        self.assertEqual(list(entry.pair([prior], [unrelated])), [(None, unrelated), (prior, None)])
        self.assertEqual(entry.contribution(prior, renamed)["gained"], ["two"])

    def test_ambiguous_aliases_and_unpaired_actions(self):
        separate = [header(["p"], ["a"]), header(["q"], ["b"])]
        together = [header(["p", "q"], ["a", "b"])]
        for first, second in ((separate, together), (together, separate)):
            with self.assertRaises(ValueError):
                list(entry.pair(first, second))
        row = {"CXC-N2": ({"a": {}}, [], {})}
        with self.assertRaises(ValueError):
            entry.compare(row, {"CXC-N2": ({}, [], {})}, {}, {}, None)

    def test_growth_and_removal(self):
        old = header(["file"], ["a", "b"], 5)
        new = header(["file"], ["b", "c", "d"], 7)
        result = entry.contribution(old, new)
        self.assertEqual((result["logicalDelta"], result["uniqueDelta"], result["repeatedDelta"]), (11, 2, 9))
        self.assertEqual((result["sizeRepeated"], result["fanoutRepeated"]), (2, 7))
        self.assertEqual(result["lost"], ["a"])
        self.assertEqual(entry.contribution(None, old)["addedOrRemovedRepeated"], 5)
        self.assertEqual(entry.contribution(new, None)["addedOrRemovedRepeated"], -14)

    def test_archived_root_and_source_boundaries(self):
        roots = dict(sourceRoot="/s", sysroot="/sdk", externalIncludes=["/abi"])
        self.assertEqual(entry.label("/s/x/../a", roots), "source/x/../a")
        with self.assertRaises(ValueError):
            entry.label("/s-other/x", roots)
        with tempfile.TemporaryDirectory() as d:
            root = Path(d).resolve()
            (root/"dir").mkdir()
            (root/"alias").symlink_to(root/"dir")
            for path in ("../file", "alias/../file", "/absolute"):
                with self.assertRaises(ValueError):
                    entry.local(root, path)
            bad = root/"codex-project-v3/joint-w.json"
            bad.parent.mkdir()
            bad.write_text('{"accepted":true}')
            with self.assertRaisesRegex(ValueError, "archive mismatch"):
                entry.baseline(root, root)


@unittest.skipUnless(os.getenv("S40HEADER_ENTRY_REPORT"), "requires the offline entry report")
class Material(unittest.TestCase):
    def test_published_totals_and_every_new_consumer(self):
        folder = Path(os.environ["S40HEADER_ENTRY_REPORT"])
        data = json.loads((folder/"summary.json").read_bytes())
        self.assertIs(data["reusable"], False)
        for name, sha in (("s40Joint", entry.h.JOINT), ("s40Inventory", entry.S40),
                          ("bloodGraph", entry.GRAPH), ("bloodN2Receipt", entry.RECEIPT)):
            self.assertEqual(data["anchors"][name], sha)
        for scope, source in (("entry", folder/"entry"), ("comparison", folder)):
            for name, meta in data[scope]["tables"].items():
                path = source/(name+".csv")
                entry.h.read(path, meta["sha256"])
                with path.open("rb") as f:
                    self.assertEqual(sum(1 for _ in f), meta["rows"]+1)
        actions = {(r["graph"], int(r["tu"])):r["action"] for r in entry.rows(folder/"entry", "tu")}
        active = {}
        for r in entry.rows(folder/"entry", "headers"):
            graph = r["graph"]
            path = entry.label(r["spelling"], data["entry"]["graphs"][graph])
            active[graph, path] = sorted(actions[graph, i] for i in json.loads(r["consumers"]))
        added = list(entry.rows(folder, "added"))
        full = list(entry.rows(folder, "headers"))
        self.assertEqual(len(added), 17)
        self.assertEqual(len(actions), 1677)
        for r in added:
            self.assertEqual(json.loads(r["gained"]), active[r["graph"], r["path"]])
            self.assertEqual(int(r["newConsumers"]), len(json.loads(r["gained"])))
        for graph, count, repetitions in (("CXC-N2", 9, 11811666), ("CX-X1", 8, 17033511)):
            rows = [r for r in full if r["graph"] == graph]
            self.assertEqual(sum(r["change"] == "added" for r in rows), count)
            self.assertEqual(sum(int(r["newRepeated"])-int(r["oldRepeated"]) for r in rows), repetitions)
            self.assertEqual(sum(int(r[k]) for r in rows for k in
                                 ("addedOrRemovedRepeated", "sizeRepeated", "fanoutRepeated")), repetitions)
        self.assertEqual(len(data["entry"]["externalRecordOnly"]), 31)


if __name__ == "__main__":
    unittest.main()
