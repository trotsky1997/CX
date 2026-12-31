#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Negative checks for the ordinary cold/hot graph reader. Never invokes a compiler."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40blood_graph as g


def function(i):
    return dict(name=f"f{i:05}", interfaceSha256="a"*64, definitionSha256="b"*64, callees=[], indirectCalls=0)


def sample(rows):
    graph = dict(schema="cxc.native-lowered-definitions.v1", scope="pre-optimization-lowir", reusable=False,
                 reason="observed", complete=True, functions=rows)
    report = dict(scope=graph["scope"], reusable=False, changes=[], behavior=[], indirectCalls=False,
                  reason="no-compatible-history", observedDefinitions=len(rows))
    return graph, report


class Graph(unittest.TestCase):
    def test_functions_edges_and_overflow(self):
        rows = [function(i) for i in range(12288)]
        rows[0]["callees"] = [f"target{i:05}" for i in range(32768)]
        self.assertEqual(g.lowered(*sample(rows))["directEdges"], 32768)
        with self.assertRaises(ValueError):
            g.lowered(*sample(rows+[function(12288)]))
        rows[-1]["callees"] = ["extra"]
        with self.assertRaises(ValueError):
            g.lowered(*sample(rows))

    def test_array_budget_excludes_brackets(self):
        rows = [function(i) for i in range(6000)]
        extra, remainder = divmod(g.BUDGET - (len(g.compact(rows))-2), len(rows))
        for i, row in enumerate(rows):
            row["name"] += "n"*(extra + int(i < remainder))
        self.assertEqual(g.lowered(*sample(rows))["loweredArrayBytes"], g.BUDGET)
        rows[-1]["name"] += "z"
        with self.assertRaises(ValueError):
            g.lowered(*sample(rows))

    def test_false_history_irregular_rows_and_partial_results(self):
        valid = function(0)
        for bad in (dict(valid, indirectCalls=True), dict(valid, indirectCalls=1048577),
                    dict(valid, name="\n"), dict(valid, callees=["x", "x"]), dict(valid, definitionSha256="a")):
            with self.assertRaises(ValueError):
                g.lowered(*sample([bad]))
        block, plan = sample([valid])
        for change in (dict(plan, reusable=True), dict(plan, observedDefinitions=0), dict(plan, indirectCalls=True)):
            with self.assertRaises(ValueError):
                g.lowered(block, change)
        refused = dict(block, complete=False, reason="observation-budget")
        declined = dict(plan, observedDefinitions=0, side="current", reason="observation-budget")
        with self.assertRaises(ValueError):
            g.lowered(refused, declined)
        self.assertEqual(g.lowered(dict(refused, functions=[]), declined)["loweredDefinitions"], 0)

    def test_generation_changed_bytes_alias_and_escape(self):
        with tempfile.TemporaryDirectory() as d:
            dag, generation = Path(d), "a"*24
            base = dag / generation
            base.mkdir()
            image = "/build/.cx/native-dag/"+generation+"/cx"
            gen = g.Generation(dag, image)
            row = dict(path=image, bytes=4, digest=hashlib.sha256(b"real").hexdigest(), device=7, inode=9)
            (base/"cx").write_bytes(b"fake")
            with self.assertRaises(ValueError):
                gen.output("app", "cx", row)
            (base/"cx").write_bytes(b"real")
            gen.output("app", "cx", row)
            for name in ("cx", "../cx", "alias"):
                with self.assertRaises(ValueError):
                    gen.output("app", name, dict(row, path=gen.prefix+"/"+name))
            (base/"other").write_bytes(b"extra")
            with self.assertRaises(ValueError):
                gen.report()


@unittest.skipUnless(os.getenv("S40BLOOD_STAGE10"), "requires original stage10 reports")
class Original(unittest.TestCase):
    def test_reject_changed_selection_without_rebuilding(self):
        stage = Path(os.environ["S40BLOOD_STAGE10"])
        cold, hot, receipt = [g.decode((stage/n).read_bytes())
                              for n in ("lowgraph.json", "lowhot.json", "before-fast.receipt")]
        fingerprint = "295d2eb111b48bb07a4d07dc06809d839f76c60a3ce5968d78c577315fdf9fb0"
        sdk, actions = g.selection(cold, hot, receipt, fingerprint)
        self.assertEqual(len(actions), 958)
        with self.assertRaises(ValueError):
            g.selection(cold, hot, receipt, "0"*64)
        missing = dict(receipt["actions"])
        missing.pop(actions[0][0])
        with self.assertRaises(ValueError):
            g.selection(cold, hot, dict(receipt, actions=missing), fingerprint)
        with self.assertRaises(ValueError):
            g.selection(cold, dict(hot, compiled=1), receipt, fingerprint)
        replay = dict(hot["impact"], reusedUnitIds=list(reversed(hot["impact"]["reusedUnitIds"])))
        with self.assertRaises(ValueError):
            g.selection(cold, dict(hot, impact=replay), receipt, fingerprint)
        first = cold["units"][0]
        key = actions[0][0]
        name = Path(first["impactReport"]).name
        gen = g.Generation(stage/"ws/.cx/native-dag", cold["outputs"]["cx"])
        report = g.decode(gen.output("impact", name, receipt["actions"][key]["outputs"]["impact"]).read_bytes())
        plan = cold["impact"]["checkPlan"][0]
        count = plan["work"]["dependencies"] + 1
        g.observations(report, plan, first, count)
        with self.assertRaises(ValueError):
            g.observations(report, dict(plan, work=dict(plan["work"], entityRows=0)), first, count)
        observed = report["declarationObservations"]
        observed["work"]["rows"] += 1
        with self.assertRaises(ValueError):
            g.observations(report, plan, first, count)


@unittest.skipUnless(os.getenv("S40BLOOD_STAGE13"), "requires candidate 13 cold/hot build reports")
class ExplicitRebuild(unittest.TestCase):
    def test_reject_mixed_cold_paths(self):
        stage = Path(os.environ["S40BLOOD_STAGE13"])
        cold, hot = (g.decode((stage / name).read_bytes()) for name in ("cold13.json", "hot13.json"))
        receipt, = (stage / "ws/.cx/native-incremental").glob("*.json")
        receipt = g.decode(receipt.read_bytes())
        fingerprint = "caf02fe41a4e42cd0defef3ceeceb2d61ae1ae7d9e7a2504d8affaa833e8baf8"
        self.assertEqual(g.cold_path(cold), ("explicit-rebuild", 0))
        g.selection(cold, hot, receipt, fingerprint)
        for reason in ("link-input-or-output-miss", "verified-link-inputs-and-output", "unknown"):
            with self.subTest(reason=reason), self.assertRaises(ValueError):
                g.selection(dict(cold, impact=dict(cold["impact"], linkReason=reason)), hot, receipt, fingerprint)
        for count in (976, 996, False):
            inc = cold["incremental"]
            changed = dict(inc, cacheWork=dict(inc["cacheWork"], matchRequests=count))
            with self.subTest(count=count), self.assertRaises(ValueError):
                g.selection(dict(cold, incremental=changed), hot, receipt, fingerprint)
        rows = cold["impact"]["checkPlan"]
        mixed = [*rows[:-1], dict(rows[-1], action="input-or-context-miss")]
        with self.assertRaises(ValueError):
            g.selection(dict(cold, impact=dict(cold["impact"], checkPlan=mixed)), hot, receipt, fingerprint)


if __name__ == "__main__":
    unittest.main()
