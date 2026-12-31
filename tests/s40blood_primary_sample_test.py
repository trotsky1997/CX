#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline controls for the walk budget, local IDs and both audit entry points."""
from collections import Counter
import copy
import os
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40blood_graph as graph
import s40blood_products as products


def facts():
    return dict(schema="cxc.native-impact-facts.v1", scope="ordinary-tu-v1", frontend="CXCfronted",
                accepted=True, target="linux-x64", safety="ordinary-native", source="/project/a.cpp", cxxEdition=29,
                work=dict(truncated=True, dependencies=1, walkNodes=16384, directCalls=3, entityRows=2),
                entities=[dict(kind="function", id=1, name="local", defined=True),
                          dict(kind="function", id=2, name=None, defined=False)],
                definitionFacts=dict(schema="cxc.native-definition-facts.v1", scope="ordinary-scalar-functions-v1",
                                     complete=False, fallbackReasons=["observation-budget"], definitions=[],
                                     overloadSets=[], calls=[]),
                primarySample=dict(schema="cxc.native-primary-sample.v1", scope="presumed-main-file",
                                   reusable=False, complete=False, rootCount=3, skippedRoots=0, primaryRoots=1,
                                   nodeLimit=True, rowLimit=False, functionSites=[dict(line=2, column=5, entity=1)],
                                   callSites=[dict(line=701, column=5, selectedEntity=2),
                                              dict(line=701, column=5, selectedEntity=None)]),
                declarationObservations=dict(schema="cxc.native-observed-declarations.v1", scope="main-file",
                                             reusable=False, truncated=False, unknown=[], records=[], functions=[],
                                             instances=[], calls=[], work=dict(nodes=0, bindings=0, maxDepth=0, fields=0,
                                                                              skipped=0, rows=0, rowBytes=0)),
                loweredDefinitions=dict(schema="cxc.native-lowered-definitions.v1", scope="pre-optimization-lowir",
                                        reusable=False, complete=True, reason="observed", functions=[]))


def plan_for(row):
    # Isolate field validation from the separate production receipt and trace checks.
    front, decl, low = row["definitionFacts"], row["declarationObservations"], row["loweredDefinitions"]
    partial = row["work"]["truncated"] or decl["truncated"]
    reason = "observation-budget" if partial else "unknown-observation" if decl["unknown"] else "no-compatible-history"
    observed = dict(scope="main-file", changes=[], reusable=False, unknown=decl["unknown"],
                    reason=reason, truncated=partial)
    if partial or decl["unknown"]:
        observed["side"] = "current"
    lower = dict(scope="pre-optimization-lowir", reusable=False, observedDefinitions=len(low["functions"]),
                 changes=[], behavior=[], indirectCalls=any(f["indirectCalls"] for f in low["functions"]),
                 reason="no-compatible-history" if low["complete"] else low["reason"])
    if not low["complete"]:
        lower["side"] = "current"
    return dict(work=copy.deepcopy(row["work"]), reason=(front["fallbackReasons"] or ["no-compatible-history"])[0],
                observedChanges=observed, loweredChanges=lower)


def via_graph(data, plan, strict=True):
    return graph.observations(data, plan, {"source": data["source"]},
                              data["work"]["dependencies"]+1, require_primary=strict)["counts"]


def via_product(data, plan, strict=True):
    return products.validate_impact(data, plan, require_lowered=True, require_primary=strict)


class Primary(unittest.TestCase):
    def refused(self, data, plan=None):
        for check in (via_graph, via_product):
            with self.subTest(validator=check.__name__), self.assertRaises((ValueError, KeyError, TypeError)):
                check(data, plan or plan_for(data))

    def test_shared_accounting_and_presumed_locations(self):
        data = facts()
        for check in (via_graph, via_product):
            values = check(data, plan_for(data))
            self.assertEqual({k: values[k] for k in graph.PRIMARY_COUNTERS},
                             dict(primarySamples=1, primaryFunctionSites=1, primaryCallSites=2, primaryLinkedCalls=1,
                                  primaryUnlinkedCalls=1, primaryNodeLimits=1, primaryRowLimits=0, primarySkippedUnits=0,
                                  primarySkippedRoots=0, primaryRoots=1))
        # An entity declared in an included file can be selected locally. The
        # same number cannot refer to it from a different unit.
        data["source"] = "/project/b.cpp"
        data["entities"].pop()
        data["work"]["entityRows"] = 1
        self.refused(data)

    def test_coverage_by_product_and_census(self):
        data = facts()
        a = Counter(via_product(data, plan_for(data)))
        self.assertEqual(a["frontendTruncated"], 1)
        products.primary_totals(a)
        products.primary_totals(Counter(moduleUnits=2))
        products.primary_totals(Counter(impactUnits=2, frontendTruncated=0))
        products.primary_totals(a + a)
        for key in ("frontendTruncated", "primarySamples", "primaryUnlinkedCalls", "primaryCallSites", "impactUnits"):
            with self.subTest(field=key), self.assertRaises(ValueError):
                changed = a.copy()
                changed[key] -= 1
                products.primary_totals(changed)

    def test_legacy_and_required(self):
        data = facts()
        del data["primarySample"]
        for check in (via_graph, via_product):
            self.assertNotIn("primarySamples", check(data, plan_for(data), False))
        self.refused(data)
        data["work"]["truncated"] = False
        data["definitionFacts"]["fallbackReasons"] = ["unsupported-body"]
        for check in (via_graph, via_product):
            self.assertEqual(check(data, plan_for(data))["primarySamples"], 0)
        data["primarySample"] = facts()["primarySample"]
        self.refused(data)

    def test_truncation_and_limits(self):
        data = facts()
        data["primarySample"].update(rootCount=16407, skippedRoots=23, primaryRoots=16384,
                                     nodeLimit=False, callSites=[])
        data["work"]["directCalls"] = 0
        self.assertEqual(via_graph(data, plan_for(data))["primarySkippedUnits"], 1)
        data = facts()
        data["work"].update(directCalls=512, walkNodes=520)
        data["primarySample"].update(rowLimit=True, nodeLimit=False)
        self.assertEqual(via_product(data, plan_for(data))["primaryRowLimits"], 1)
        # Reaching a limit exactly does not prove an extra insertion was attempted.
        data["work"]["walkNodes"] = 16384
        data["primarySample"].update(rowLimit=False, nodeLimit=True)
        self.assertEqual(via_graph(data, plan_for(data))["primaryRowLimits"], 0)

    def test_budget_inconsistencies(self):
        for key, value in (("walkNodes", 16385), ("walkNodes", 16383), ("walkNodes", True),
                           ("directCalls", 513), ("directCalls", 1), ("directCalls", 3.0),
                           ("entityRows", 257), ("entityRows", 1), ("entityRows", 2.0),
                           ("truncated", 1), ("truncated", False)):
            with self.subTest(key=key, value=value):
                data = facts()
                data["work"][key] = value
                self.refused(data)
        for key, value in (("nodeLimit", False), ("nodeLimit", 1), ("rowLimit", True), ("rowLimit", 0),
                           ("rootCount", True), ("rootCount", -1), ("rootCount", 0), ("rootCount", 2**32),
                           ("rootCount", 16385), ("rootCount", 16384), ("skippedRoots", 1),
                           ("skippedRoots", False), ("primaryRoots", True), ("primaryRoots", 4),
                           ("complete", True), ("complete", 0), ("reusable", 0), ("reusable", True),
                           ("schema", "v2"), ("scope", "physical-main-file"), ("spurious", False),
                           ("functionSites", {}), ("callSites", None)):
            with self.subTest(key=key, value=value):
                data = facts()
                data["primarySample"][key] = value
                self.refused(data)

    def test_entities_and_rows(self):
        for key, value in (("id", True), ("id", 2), ("kind", "type"), ("defined", 1), ("name", []),
                           ("name", "α"*65), ("sharedId", 42)):
            data = facts()
            data["entities"][0][key] = value
            self.refused(data)
        for key in ("functionSites", "callSites"):
            target = "entity" if key == "functionSites" else "selectedEntity"
            for prop, value in (("line", True), ("line", 0), ("line", 2**32), ("column", 0), ("column", 1.0),
                                (target, 0), (target, True), (target, "2"), (target, -1), (target, 3),
                                ("file", "/project/a.cpp")):
                data = facts()
                data["primarySample"][key][0][prop] = value
                self.refused(data)
        for ids in ([None], [1, 1], [2, 1], [1, 2, 3]):
            data = facts()
            data["primarySample"]["functionSites"] = [dict(line=2, column=4, entity=i) for i in ids]
            self.refused(data)

    def test_misplaced_module_and_fallback(self):
        data = facts()
        for key, value in (("complete", True), ("fallbackReasons", ["unsupported-body"]),
                           ("fallbackReasons", ["observation-budget", "unsupported-body"]), ("calls", [{}])):
            damaged = copy.deepcopy(data)
            damaged["definitionFacts"][key] = value
            self.refused(damaged)
        plan = plan_for(data)
        self.refused(data, dict(plan, primarySample=data["primarySample"]))
        self.refused(data, dict(plan, work=dict(plan["work"], directCalls=4)))
        self.refused(data, dict(plan, loweredChanges=dict(plan["loweredChanges"], reusable=True)))
        self.refused(data, dict(plan, observedChanges=dict(plan["observedChanges"], truncated=False)))
        for item in ({"primarySample": None}, {"primarySample": data["primarySample"]}):
            with self.assertRaises(ValueError):
                graph.module_facts(item, {}, {}, "", None, {}, {})
            with self.assertRaises(ValueError):
                products.validate_lowered(item, {}, True, module=True)
            with self.assertRaises(ValueError):
                products.validate_lowered({}, item, True, module=True)
        with self.assertRaises(ValueError):
            graph.observations(data, plan, {"source": "/project/b.cpp"}, 2, require_primary=True)


@unittest.skipUnless(os.environ.get("S40BLOOD_PRIMARY"), "provide the archived candidate-13 primary CLI directory")
class Captured(unittest.TestCase):
    def test_real_reports(self):
        root = Path(os.environ["S40BLOOD_PRIMARY"])
        expected = {"crowded": (2, 3, 2, 1, 0, 1, 0), "mapped": (2, 3, 2, 1, 0, 1, 0),
                    "many_calls": (2, 512, 512, 0, 0, 1, 0), "roots": (1, 0, 0, 0, 1, 0, 37)}
        fields = ("primaryFunctionSites", "primaryCallSites", "primaryLinkedCalls", "primaryUnlinkedCalls",
                  "primaryNodeLimits", "primaryRowLimits", "primarySkippedRoots")
        for name in (*expected, "included", "direct", "unsupported"):
            with self.subTest(name=name):
                data = graph.decode((root/(name+".impact.json")).read_bytes())
                self.assertEqual(data["source"].split("/")[-1], name+".cpp")
                sampled = name in expected
                plan = plan_for(data)
                values = via_product(data, plan)
                self.assertEqual(values["primarySamples"], int(sampled))
                self.assertEqual(tuple(values[k] for k in fields), expected.get(name, (0,)*len(fields)))
                if not sampled:
                    with self.assertRaises(ValueError):
                        via_product(dict(data, primarySample=facts()["primarySample"]), plan)
                else:
                    counts = via_graph(data, plan)
                    self.assertEqual({k: counts[k] for k in graph.PRIMARY_COUNTERS},
                                     {k: values[k] for k in graph.PRIMARY_COUNTERS})
                    if name == "mapped":
                        self.assertIn(701, [r["line"] for r in data["primarySample"]["functionSites"]])
                    bad = copy.deepcopy(data)
                    del bad["primarySample"]
                    for check in (via_graph, via_product):
                        with self.assertRaises(ValueError):
                            check(bad, plan)


if __name__ == "__main__":
    unittest.main()
