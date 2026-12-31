#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline negative cases for changed production actions and the component gate."""

import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_budget as budget
import s40header_entry as entry
import s40header_transition as transition

CXC, CX = entry.NAMES


def unit(key):
    return dict(source=key, headers=2, headerBytes=60, calls=3, lookups=2)


class Transitions(unittest.TestCase):
    def test_insert_before_existing_consumer(self):
        old = {"a": unit("a"), "c": unit("c")}
        new = dict(old, b=unit("b"))
        names, rows, changes = entry.action_deltas(CXC, old, new)
        self.assertEqual(entry.reindex(old, {"x": (1, 2)}, names), entry.reindex(new, {"x": (1, 4)}, names))
        self.assertNotEqual(entry.reindex(old, {"x": (1, 2)}, names), entry.reindex(new, {"x": (1, 2)}, names))
        self.assertIsNone(rows[1]["oldHeaderBytes"])
        self.assertEqual(changes["added"]["deltaHeaderBytes"], 60)
        with self.assertRaises(ValueError):
            entry.reindex(old, {"x": (0, 4)}, names)

    def test_remove_and_add_with_unchanged_cardinality(self):
        old = {"a": unit("a"), "d": unit("d")}
        new = {"b": unit("b"), "d": unit("d")}
        names, rows, changes = entry.action_deltas(CXC, old, new)
        self.assertIsNone(rows[0]["newHeaders"])
        self.assertEqual(changes["removed"]["deltaProbeAttempts"], -3)
        self.assertNotEqual(entry.reindex(old, {"x": (0, 1)}, names), entry.reindex(new, {"x": (0, 1)}, names))
        self.assertEqual(entry.reindex(old, {"x": (0, 2)}, names), entry.reindex(new, {"x": (0, 2)}, names))
        with self.assertRaisesRegex(ValueError, "changed source"):
            entry.action_deltas(CXC, old, {"a": unit("b")})

    def test_membership_table_is_not_optional(self):
        old = {CXC: ({"a": unit("a")}, [], {}), CX: ({}, [], {})}
        new = {CXC: ({"b": unit("b")}, [], {}), CX: ({}, [], {})}
        axes = {k: entry.action_deltas(k, old[k][0], new[k][0]) for k in entry.NAMES}
        comparison = {"graphs": {k: {"actionChanges": v[2]} for k, v in axes.items()}}
        records = [{k: str(v) if v is not None else "" for k, v in r.items()} for r in axes[CXC][1]]
        with patch.object(entry, "rows", side_effect=[records, records, []]):
            budget.verify_membership(None, comparison, old, new)
        for mutation in (records[1:], records + records, list(reversed(records))):
            with (
                patch.object(entry, "rows", side_effect=[records, mutation]),
                self.assertRaisesRegex(ValueError, "membership"),
            ):
                budget.verify_membership(None, comparison, old, new)
        comparison["graphs"][CXC]["actionChanges"]["removed"]["actions"] = 0
        with self.assertRaisesRegex(ValueError, "unbound graph membership"):
            budget.verify_membership(None, comparison, old, new)

    def test_source_hash_change_with_equal_metrics(self):
        actions = {(CXC, "a"): "source/dev/src/a.cpp"}
        records = [[dict(graph=CXC, action="a", sourceSha256=s * 64)] for s in "ab"]
        with patch.object(entry, "rows", side_effect=records):
            (row,) = budget.action_identities(None, None, actions, actions)
        self.assertEqual(row["sourceChange"], "modified")

    def test_decomposition(self):
        left = ({"x": {}, "y": {}}, [dict(consumers={"x", "y"}, component="owner", size=20)], {})
        right = ({"y": {}, "z": {}}, [dict(consumers={"y", "z"}, component="owner", size=12)], {})
        a, b = entry.decompose(CXC, left, right)
        self.assertEqual((a["sharedDelta"], a["removedActions"], a["addedActions"], a["net"]), (-8, 20, 12, -16))
        self.assertEqual((b["sharedDelta"], b["removedActions"], b["addedActions"], b["net"]), (0, 1, 1, 0))

    def test_two_generations_and_make_are_independent(self):
        rows = [
            dict(id=name, relative=path, source="/src/" + path, sha256="a" * 64, sourceBytes=8)
            for name, path in zip(
                ("entry/cxc", "entry/cxc_native", "core/type"),
                ("dev/cxc.cpp", "dev/cppgm.cpp", "dev/src/core/type.cpp"),
            )
        ]
        steps = [
            dict(
                id=r["id"],
                source=r["source"],
                sourceSha256=r["sha256"],
                argv=["cxc"],
                object=i,
                dependencyFacts=i,
                diagnosticFacts=i,
                accepted=True,
                rc=0,
                timedOut=False,
            )
            for i, r in enumerate(rows)
        ]
        gen = dict(producer="cxc", attempted=3, accepted=3, notAttempted=0, actions=steps)
        receipt = dict(
            sourceCount=3,
            sourceInventory=rows,
            sourceBytes=24,
            sourceRoot="/src",
            generation1=gen,
            generation2=copy.deepcopy(gen),
        )
        transition.check_manifest(receipt, ["core/type"])
        for mutation in ("generation1", "generation2", "retarget", "hash", "manifest"):
            bad = copy.deepcopy(receipt)
            if mutation.startswith("generation"):
                bad[mutation]["actions"].pop()
            elif mutation == "retarget":
                bad["sourceInventory"][-1]["relative"] = "dev/src/core/other.cpp"
            elif mutation == "hash":
                bad["generation1"]["actions"][0]["sourceSha256"] = "c" * 64
            with self.subTest(case=mutation), self.assertRaises(ValueError):
                transition.check_manifest(bad, [] if mutation == "manifest" else ["core/type"])


class Explanations(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.path = self.root / "include/metrics"
        self.path.parent.mkdir()
        contents = b'#include<vector>\n#include "support.h"\nstruct Metrics {};\n'
        self.path.write_bytes(contents)
        self.file = dict(
            path="source/include/metrics",
            aliases={"source/include/metrics"},
            consumers={"tu/a/x.cpp"},
            component="include",
            size=len(contents),
            sha=entry.h.digest(contents),
            identity=(CX, 1, 2),
            kind="extensionless-header",
        )
        self.roots = {CX: {"source": self.root}}
        self.key = "added/" + CX + "/" + self.file["path"]
        self.expected, self.texts = budget.template("b" * 64, self.roots, [], {}, [(CX, self.file)])
        self.notes = copy.deepcopy(self.expected)
        self.notes["reviews"][self.key]["note"].update(
            symbol="Metrics",
            reason="Metrics owns the measurements for a stream.",
            audience="tu/a/x.cpp collects measurements from the runtime.",
            dependencies="vector stores samples, support.h declares the timer.",
        )

    def test_public_dependency_coverage(self):
        budget.review(self.expected, self.notes, self.texts)
        for field, value in (
            ("reason", "Metrics TODO"),
            ("dependencies", "vector collects the measurements."),
            ("dependencies", "myvector collects samples, support.h declares the timer."),
            ("audience", "tu/a/x.cpp.bak collects wall clock times."),
        ):
            bad = copy.deepcopy(self.notes)
            bad["reviews"][self.key]["note"][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                budget.review(self.expected, bad, self.texts)
        for source in ("#include TARGET_HEADER", "#/**/include TARGET", "#inc\\\nlude <vector>"):
            with self.assertRaisesRegex(ValueError, "unresolved"):
                budget.includes(source, literal_only=True)

    def test_fragment_in_existing_translation_unit(self):
        fragment_path = self.root / "body.inc"
        fragment_path.write_text("int implementation() { return 42; }")
        fragment = dict(
            self.file,
            path="source/body.inc",
            aliases={"source/body.inc"},
            kind="text-fragment",
            size=fragment_path.stat().st_size,
            sha=entry.h.digest(fragment_path.read_bytes()),
        )
        source = self.root / "host.cpp"
        source.write_text('#include "body.inc"\n')
        data = [dict(graph=CX, action="tu/a/x.cpp", sourceSha256=entry.h.digest(source.read_bytes()))]
        additions = [(CX, fragment)]
        hosts = budget.source_evidence(
            self.roots, {CX: [fragment]}, additions, data, {(CX, "tu/a/x.cpp"): "source/host.cpp"}
        )
        spec, _ = budget.template("b" * 64, self.roots, [], {}, additions, hosts_by_graph=hosts)
        (review,) = spec["reviews"].values()
        self.assertEqual(review["hosts"], [dict(path="source/host.cpp", sha256=data[0]["sourceSha256"], line=1)])
        source.write_text('#include "other.inc"\n')
        with self.assertRaisesRegex(ValueError, "archive mismatch"):
            budget.template("b" * 64, self.roots, [], {}, additions, hosts_by_graph=hosts)

    def test_inventory_pin_is_not_a_parameter(self):
        before = self.root / "summary.json"
        before.write_text('{"schema":"invented"}')
        with self.assertRaisesRegex(ValueError, "archive mismatch"):
            budget.certificates(self.root, self.root, entry.h.digest(before.read_bytes()))

    def test_public_alias_and_restored_name(self):
        file = self.file
        alias = "source/include/metrics_compat"
        file["aliases"].add(alias)
        row = dict(
            graph=CX,
            path=file["path"],
            newSha256=file["sha"],
            newAliases=json.dumps(sorted(file["aliases"])),
            oldAliases=json.dumps([file["path"]]),
        )
        additions = []
        with patch.object(entry, "rows", side_effect=[[row], [dict(row, oldAliases="[]")]]):
            exposed = budget.public_growth(self.root, {CX: [file]}, additions)
        self.assertEqual(exposed[CX, file["path"]], file["aliases"])
        self.assertEqual(additions, [(CX, file)])
        with self.assertRaisesRegex(ValueError, "not an archived regular file"):
            budget.source_evidence(self.roots, {CX: [file]})
        with self.assertRaisesRegex(ValueError, "ambiguous current"):
            list(entry.pair([], [file, file]))

    def test_explanation_cannot_waive_overrun_or_missing_input(self):
        self.assertEqual(budget.gate_status([{}], False), "exceeded")
        self.assertEqual(budget.gate_status([], True), "missing-review")
        self.assertEqual(budget.gate_status([], False), "within-limits")
        budget.source_evidence(self.roots, {CX: [self.file]})
        self.path.write_bytes(b"x" * self.file["size"])
        with self.assertRaisesRegex(ValueError, "archive mismatch"):
            budget.source_evidence(self.roots, {CX: [self.file]})
        self.path.unlink()
        with self.assertRaises(ValueError):
            budget.source_evidence(self.roots, {CX: [self.file]})


@unittest.skipUnless(os.getenv("S40HEADER_TRANSITION"), "requires the S40blood release-13 inventory and budget")
class Release(unittest.TestCase):
    def test_published_inventory_and_budget(self):
        root = Path(os.environ["S40HEADER_TRANSITION"])
        d = entry.document(root / "report/summary.json", transition.BLOOD)
        self.assertEqual((d["anchors"]["s40Inventory"], d["anchors"]["s40Joint"]), (entry.S40, entry.h.JOINT))
        self.assertEqual(d["prior"]["inventorySha256"], budget.ENTRY)
        self.assertFalse(d["entry"]["externalRecordOnly"])
        self.assertEqual([d["entry"]["graphs"][g]["allInputs"]["tus"] for g in entry.NAMES], [722, 958])
        self.assertEqual(d["comparison"]["graphs"][CXC]["actionChanges"]["shared"]["actions"], 719)
        self.assertEqual(d["prior"]["comparison"]["graphs"][CXC]["effects"]["removed"], 4)
        actions = list(entry.rows(root / "report", "membership"))
        self.assertEqual(len(actions), 3)
        self.assertEqual(sum(int(a["deltaHeaderBytes"]) for a in actions), 3363626)
        folder = root / "reviewed"
        gate = json.loads((folder / "gate.json").read_bytes())
        budget.verify_tables(folder, gate, ("action-identities",))
        status = entry.document(folder / "budget.json", gate["budgetSha256"])
        self.assertEqual((gate["status"], status["status"]), ("exceeded", "exceeded"))
        self.assertEqual(len(gate["publicAdditions"]), 2)
        self.assertTrue(status["explanationsBound"])
        self.assertEqual(
            (status["overBudgetComponents"], len(status["violations"]), status["reviewItems"]), (37, 42, 50)
        )
        budget.verify_tables(folder, status, ("changes", "overruns", "components"))


if __name__ == "__main__":
    unittest.main()
