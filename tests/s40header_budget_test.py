#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import s40header_budget as b


def header(name, size=10, users=("A",), component="src"):
    path = "source/"+component+"/"+name
    return dict(path=path, aliases={path}, consumers=set(users), component=component, size=size,
                identity=("CX-X1", 1, 2), sha=b.h.digest(b"x"*size), kind="header")


def graphs(*files):
    return {"CX-X1": list(files), "CXC-N2": []}


class Budget(unittest.TestCase):
    def test_independent_limits_no_offsets(self):
        old = header("old.hpp", 50)
        new = header("new.hpp", 12, component="support/cx/core")
        rows, _, added, violations = b.compare(graphs(old), graphs(new))
        self.assertEqual(added, [("CX-X1", new)])
        self.assertEqual([(v["component"], v["metric"], v["budget"], v["excess"]) for v in violations],
                         [("support/cx/core", "headers", 0, 1), ("support/cx/core", "logicalBytes", 0, 12)])
        self.assertEqual(rows[0]["delta"]["logicalBytes"], -50)
        self.assertEqual(rows[0]["measured"]["headers"], 0)
        self.assertFalse(b.compare(graphs(old), graphs())[-1])

    def test_file_limit_even_if_bytes_fall(self):
        old = graphs(header("a.hpp", 20))
        new = graphs(header("a.hpp", 3), header("b.hpp", 4))
        self.assertEqual([r["metric"] for r in b.compare(old, new)[-1]], ["headers"])

    def test_fanout_even_if_count_falls(self):
        old = graphs(header("a.hpp"), header("b.hpp"))
        new = graphs(header("a.hpp", users=("A", "B", "C")))
        self.assertEqual([(r["metric"], r["excess"]) for r in b.compare(old, new)[-1]], [("logicalBytes", 10)])
        self.assertFalse(b.compare(old, old)[-1])

    def test_alias_split_merge_and_reassignment(self):
        a, c = header("a.hpp"), header("c.hpp")
        both = dict(a, aliases=a["aliases"] | c["aliases"])
        self.assertFalse(b.compare(graphs(a), graphs(both))[-1])
        for x, y in ((graphs(a, c), graphs(both)), (graphs(both), graphs(a, c)),
                     (graphs(a), graphs(dict(a, component="misc")))):
            with self.assertRaises(ValueError):
                b.compare(x, y)

    def test_alias_once_per_action_and_physical_owner(self):
        g = "CX-X1"
        rows = dict(
            tu=[dict(graph=g, tu="0", action="A", source="/src/src/s.cpp")],
            physical=[dict(graph=g, physical="x", device="1", inode="2", sha256="c"*64, aliases="2", bytes="10")],
            aliases=[dict(graph=g, physical="x", alias=i, spelling="/src/src/"+name,
                          component="src", location="private") for i, name in (("0", "a.hpp"), ("1", "./a.hpp"))],
            inputs=[dict(graph=g, physical="x", tu="0", alias=i, role="header") for i in ("0", "1")],
            headers=[dict(graph=g, physical="x", spelling="/src/src/a.hpp", kind="header", component="src",
                          consumerCount="1", logicalBytes="10", repeatedLogicalBytes="0", consumers="[0]")])
        meta = dict(sourceRoot="/src", sysroot="/sdk", externalIncludes=[],
                    headerComponents={"src": dict(headers=1, uniqueBytes=10, tuPhysicalPairs=1,
                                                  logicalBytes=10, repeatedLogicalBytes=0)})
        inv = {"graphs": {g: meta, "CXC-N2": {"headerComponents": {}}}}
        with patch.object(b.entry, "rows", side_effect=lambda folder, table: rows[table]):
            files, _ = b.input_rows(None, inv)
            self.assertEqual(len(files[g][0]["aliases"]), 2)
            self.assertEqual(files[g][0]["consumers"], {"A"})
            saved = copy.deepcopy(rows)
            for bad in ("missing", "other owner", "duplicate identity", "double count", "mislabel"):
                rows = copy.deepcopy(saved)
                if bad == "missing":
                    rows["headers"].clear()
                elif bad == "other owner":
                    rows["aliases"][1].update(spelling="/src/support/cx/core/a.hpp",
                                              component="support/cx/core", location="support")
                elif bad == "duplicate identity":
                    rows["physical"].append(dict(rows["physical"][0], physical="y"))
                elif bad == "double count":
                    rows["headers"][0].update(consumerCount="2", consumers="[0,0]", logicalBytes="20")
                else:
                    rows["aliases"][0]["component"] = "misc"
                with self.subTest(bad=bad), self.assertRaises(ValueError):
                    b.input_rows(None, inv)


class Evidence(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.final = Path(temp.name)
        self.path = self.final/"src12/src/metrics.hpp"
        self.path.parent.mkdir(parents=True)
        text = b"#include <vector>\nstruct Metrics { std::vector<int> sizes; };\n"
        self.path.write_bytes(text)
        self.file = dict(header("metrics.hpp", len(text), ("tu/cx/a.cpp",)), sha=b.h.digest(text))
        self.rows, self.changes, self.added, self.violations = b.compare(graphs(), graphs(self.file))
        self.expected, self.texts = b.template(b.ENTRY, self.final, self.rows, self.changes, self.added)
        self.component = "component/CX-X1/src"
        self.addition = "added/CX-X1/source/src/metrics.hpp"
        self.notes = copy.deepcopy(self.expected)
        reviews = self.notes["reviews"]
        reviews[self.component]["note"].update(symbol="Metrics", reason=(
            f"metrics.hpp defines Metrics and adds 1 physical header and {len(text)} logical bytes."))
        reviews[self.addition]["note"].update(symbol="Metrics", reason="Metrics stores the observed byte sizes.",
            audience="tu/cx/a.cpp collects and publishes the observations.",
            dependencies="vector holds the observed sizes during collection.")

    def test_explanation_is_never_exemption(self):
        b.review(self.expected, self.notes, self.texts)
        data = b.write_report(self.final, self.rows, self.changes, self.violations, self.expected, self.notes)
        self.assertEqual(data["status"], "exceeded")
        self.assertTrue(data["explanationsBound"])
        self.assertFalse(data["reusable"])
        self.assertEqual(len(data["violations"]), 2)

    def test_changed_bytes_same_size(self):
        self.path.write_bytes(b"x"*self.file["size"])
        with self.assertRaisesRegex(ValueError, "archive mismatch"):
            b.template(b.ENTRY, self.final, self.rows, self.changes, self.added)

    def test_missing_stale_or_vague_review(self):
        for bad in ("missing", "stale", "added", "aliases", "consumers", "role", "fake symbol",
                    "other consumer", "fake dependency", "omitted overrun", "unwitnessed file", "waiver"):
            draft = copy.deepcopy(self.notes)
            reviews = draft["reviews"]
            item = reviews[self.addition]
            note = item["note"]
            if bad == "missing":
                del reviews[self.component]
            elif bad == "stale":
                draft["entrySha256"] = "1"*64
            elif bad == "added":
                item["measurement"]["sha256"] = "2"*64
            elif bad == "aliases":
                item["measurement"]["aliases"].append("source/new")
            elif bad == "consumers":
                item["consumers"].append("tu/cx/b.cpp")
            elif bad == "role":
                note["reason"] = "Metrics TODO"
            elif bad == "fake symbol":
                note.update(symbol="OtherMetrics", reason="OtherMetrics stores the observed byte sizes.")
            elif bad == "other consumer":
                note["audience"] = "tu/cx/a.cpp.bak consumes all of the observed sizes."
            elif bad == "fake dependency":
                note["dependencies"] = "set makes repeated sizes unique during insertion."
            elif bad == "omitted overrun":
                reviews[self.component]["note"]["reason"] = "metrics.hpp stores Metrics for measured input sizes."
            elif bad == "unwitnessed file":
                reviews[self.component]["note"]["reason"] = reviews[self.component]["note"]["reason"].replace(
                    "metrics.hpp", "else.hpp")
            else:
                draft["waive"] = True
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                b.review(self.expected, draft, self.texts)

    def test_same_leaf_name_different_owners(self):
        source = self.final/"n12/srcblood12/src/metrics.hpp"
        source.parent.mkdir(parents=True)
        source.write_bytes(b"struct ArchiveCounts {};\n")
        row = dict(self.file, sha=b.h.digest(source.read_bytes()), size=source.stat().st_size,
                   identity=("CXC-N2", 1, 2))
        after = graphs(self.file)
        after["CXC-N2"] = [row]
        template, texts = b.template(b.ENTRY, self.final, *b.compare(graphs(), after)[:3])
        self.assertEqual(len(template["reviews"]), 4)
        self.assertNotIn("Metrics", texts["added/CXC-N2/source/src/metrics.hpp"])
        self.assertIn("Metrics", texts[self.addition])


@unittest.skipUnless(os.environ.get("S40HEADER_BUDGET_REPORT"), "set S40HEADER_BUDGET_REPORT for archive results")
class PublishedPair(unittest.TestCase):
    def test_budget_tables(self):
        path = Path(os.environ["S40HEADER_BUDGET_REPORT"])
        report = json.loads((path/"budget.json").read_bytes())
        self.assertEqual((report["baselineSha256"], report["entrySha256"]), (b.entry.S40, b.ENTRY))
        self.assertEqual((report["status"], report["reusable"], report["explanationsBound"]), ("exceeded", False, True))
        self.assertEqual((len(report["components"]), report["overBudgetComponents"]), (89, 30))
        self.assertEqual(sorted(x["metric"] for x in report["violations"]), ["headers"]*5 + ["logicalBytes"]*30)
        self.assertEqual(sum("headers" in x["excess"] for x in report["components"]), 5)
        for graph, count in (("CXC-N2", 17), ("CX-X1", 13)):
            self.assertEqual(sum("logicalBytes" in x["excess"] for x in report["components"] if x["graph"] == graph),
                             count)
        for row in report["components"]:
            self.assertEqual(row["excess"], {k: row["measured"][k]-row["baseline"][k] for k in b.LIMITS
                                              if row["measured"][k] > row["baseline"][k]})
        notes = json.loads(b.h.read(path/report["reviewFile"], report["reviewSha256"]))
        self.assertEqual(len(notes["reviews"]), 47)
        b.verify_tables(path, report, ("components", "overruns", "changes"))


if __name__ == "__main__":
    unittest.main()
