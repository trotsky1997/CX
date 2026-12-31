#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline tests for report-local sites, query filtering and archived byte bindings."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / "tools"), str(HERE)]
import s40blood_sites as sites
from s40blood_primary_sample_test import facts, plan_for


class Lookup(unittest.TestCase):
    def test_coincident_positions_unknown_name_and_missing_entity(self):
        raw = facts()
        result = sites._sites(raw, None)
        first, second = result["calls"]
        self.assertEqual((first["line"], first["column"]), (second["line"], second["column"]))
        self.assertEqual(first["selectedEntity"], 2)
        self.assertEqual(first["target"], dict(name=None, defined=False, functionSite=None))
        self.assertIsNone(second["target"])
        # The selected entity has no observed binding. Don't infer a caller.
        raw["entities"][1]["name"] = "local"
        self.assertEqual(len(sites._sites(raw, "local")["calls"]), 1)
        self.assertEqual(sites._sites(raw, "missing")["calls"], [])

    def test_overloads_keep_distinct_binding_locations(self):
        raw = facts()
        raw["entities"][1]["name"] = "local"
        raw["primarySample"]["functionSites"].append(dict(entity=2, line=7, column=9))
        result = sites._sites(raw, "local")
        self.assertEqual([r["entity"] for r in result["functions"]], [1, 2])
        self.assertEqual(result["calls"][0]["target"]["functionSite"], dict(line=7, column=9))

    def test_absent_sample_and_invalid_selectors(self):
        self.assertEqual(sites._sites({}, "f")["status"], "no-budget-sample")
        for path in ("", ".", "../a", "src/../b", "src//a", "/src/a", "src/a/", "src/a\0"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                sites._relative(path)
        for kwargs in ({}, dict(summary="g"), dict(pin="a"*64, hot="h", receipt="r"),
                       dict(summary="g", pin="a"*64, receipt="r")):
            with self.assertRaises(ValueError):
                sites.locate(None, None, "a"*64, **kwargs)


class Archive(unittest.TestCase):
    """Small unit fixtures isolate the pinned-query path from full graph verification."""

    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.dag = Path(scratch.name)
        self.folder = self.dag / ("a"*24)
        self.folder.mkdir()
        self.prefix = "/project/.cx/native-dag/" + self.folder.name
        self.sha = "b"*64
        self.cold, self.summary = self.dag/"cold.json", self.dag/"graph.json"
        self.report = dict(schema="cx.s40blood-graph.v1", requirePrimary=True, reusable=False,
                           compilerSha256=self.sha, artifacts=dict(generation=self.prefix), imageSha256="e"*64,
                           units=[], translationUnits=3, sources=2, totals=dict(primarySamples=3), impactReports=3,
                           reportSha256=dict(hot="c"*64, receipt="d"*64))
        self.build = dict(compiler=dict(driverSha256=self.sha, frontendSha256=self.sha),
                          outputs=dict(cx=self.prefix+"/cx"), units=[], impact=dict(checkPlan=[]))
        for index, (package, source) in enumerate((("one", "a.cpp"), ("two", "a.cpp"), ("three", "b.cpp"))):
            self.add(index, package, source)
        self.update()

    def add(self, index, package, source):
        data = facts()
        data["source"] = "/project/"+source
        data["entities"][1]["name"] = package
        key = "tu/"+package+"/"+source
        raw = sites.graph.compact(data)
        name = f"package-{index}-0.impact.json"
        (self.folder/name).write_bytes(raw)
        plan = dict(plan_for(data), unit=key)
        unit = dict(source=data["source"], package=package, impactReport=self.prefix+"/"+name, moduleScan=[],
                    impactSha256=sites.digest(raw), objectSha256="f"*64)
        self.build["units"].append(unit)
        self.build["impact"]["checkPlan"].append(plan)
        self.report["units"].append(dict(unit=key, sourceSha256="0"*64, impactSha256=unit["impactSha256"],
            objectSha256=unit["objectSha256"], artifactBytes=dict(impact=len(raw)),
            **sites.graph.observations(data, plan, unit, 2, require_primary=True)))

    def update(self):
        raw = sites.graph.compact(self.build)
        self.cold.write_bytes(raw)
        self.report["reportSha256"]["cold"] = sites.digest(raw)
        snapshot = sites.graph.compact(self.report)
        self.summary.write_bytes(snapshot)
        self.pin = sites.digest(snapshot)

    def query(self, **kwargs):
        return sites.locate(self.cold, self.dag, self.sha, summary=self.summary, pin=self.pin, **kwargs)

    def test_same_relative_source_in_several_packages(self):
        result = self.query()
        self.assertEqual(result["totals"]["calls"], 6)
        self.assertIn("#line", result["notice"])
        self.assertTrue(all(result[k] is False for k in ("reusable", "skipChecks", "skipTests", "complete")))
        # Source filtering must avoid reading the third unit.
        (self.folder/"package-2-0.impact.json").unlink()
        both = self.query(source="a.cpp")
        self.assertEqual(both["totals"]["checkedImpactReports"], 2)
        self.assertEqual([r["calls"][0]["target"]["name"] for r in both["units"]], ["one", "two"])
        second, = self.query(source="a.cpp", function="two")["units"]
        self.assertEqual(second["unit"], "tu/two/a.cpp")
        self.assertEqual(second["functions"], [])
        self.assertEqual(self.query(source="a.cpp", function="absent")["units"], [])
        with self.assertRaises(ValueError):
            self.query(source="missing.cpp")
        with self.assertRaises(ValueError):
            self.query(function="one")

    def test_module_uses_no_impact_report(self):
        module = dict(unit="tu/three/b.cpp", module="pkg", reason="separate-frontend-or-module",
                      objectSha256="f"*64, sourceSha256="0"*64)
        self.report["units"][2] = module
        self.build["units"][2] = dict(package="three", moduleScan=["pkg"], module="pkg",
                                      objectSha256="f"*64, source="/project/b.cpp")
        self.build["impact"]["checkPlan"][2] = dict(unit=module["unit"], reason=module["reason"])
        self.report["totals"]["primarySamples"] = self.report["impactReports"] = 2
        self.update()
        result = self.query(source="b.cpp")
        self.assertEqual(result["units"][0]["status"], "module")
        self.assertEqual(result["totals"]["checkedImpactReports"], 0)
        self.assertIn("#line", next(sites.lines(result)))

    def test_byte_pins_and_path_binding(self):
        path = self.folder/"package-0-0.impact.json"
        for file in (self.cold, self.summary, path):
            with self.subTest(path=file):
                raw = file.read_bytes()
                file.write_bytes(raw[:-1]+b" ")
                with self.assertRaisesRegex(ValueError, "archive mismatch"):
                    self.query()
                file.write_bytes(raw)
        alias = self.folder/"original"
        path.rename(alias)
        path.symlink_to(alias)
        with self.assertRaisesRegex(ValueError, "regular file"):
            self.query()

    def test_mixed_identity_legacy_or_wrong_unit(self):
        for doc, key, value in (
            (self.report, "compilerSha256", "9"*64),
            (self.report, "requirePrimary", False),
            (self.report["artifacts"], "generation", self.prefix+"1"),
            (self.report["units"][0], "impactSha256", "7"*64),
            (self.report["units"][0]["counts"], "primaryCallSites", 0),
            (self.build["impact"]["checkPlan"][0]["work"], "entityRows", 9),
            (self.build["units"][0], "source", "/project/b.cpp"),
            (self.build["units"][0], "impactReport", self.prefix+"/../package-0-0.impact.json"),
        ):
            original = doc[key]
            doc[key] = value
            self.update()
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.query()
            doc[key] = original


@unittest.skipUnless(os.environ.get("S40BLOOD_PRIMARY"), "set S40BLOOD_PRIMARY to the compiler CLI output")
class CompilerReports(unittest.TestCase):
    def load(self, label):
        path = Path(os.environ["S40BLOOD_PRIMARY"]) / (label+".impact.json")
        raw = sites.graph.decode(path.read_bytes())
        sites.graph.primary_sample(raw, plan_for(raw), require_primary=True)
        return raw

    def test_presumed_lines_and_targets(self):
        for label, line in (("crowded", 3), ("mapped", 701)):
            raw = self.load(label)
            result = sites._sites(raw, None)
            local, header, unknown = sorted(result["calls"], key=lambda c: c["column"])
            self.assertEqual([(c["line"], c["column"]) for c in (local, header, unknown)],
                             [(line, 21), (line, 37), (line, 47)])
            self.assertEqual(local["target"], dict(name="local_value", defined=True,
                                                    functionSite=dict(line=2, column=5)))
            self.assertEqual(header["target"], dict(name="early", defined=True, functionSite=None))
            self.assertIsNone(unknown["target"])
            self.assertEqual(sites._sites(raw, "early")["calls"], [header])
            self.assertEqual(sites._sites(raw, "main")["calls"], [])
            self.assertEqual(sites._sites(raw, "remote")["calls"], [])

    def test_budget_and_complete_samples(self):
        calls = sites._sites(self.load("many_calls"), "value")
        self.assertEqual(len(calls["calls"]), 512)
        roots = sites._sites(self.load("roots"), "main")
        self.assertEqual(roots["limits"]["skippedRoots"], 37)
        self.assertEqual(roots["functions"][0]["line"], 16414)
        for label in ("included", "direct", "unsupported"):
            self.assertEqual(sites._sites(self.load(label), None)["status"], "no-budget-sample")

    def test_refuse_cross_unit_join(self):
        crowded, small = self.load("crowded"), self.load("direct")
        crowded["entities"] = small["entities"]
        with self.assertRaises(ValueError):
            sites.graph.primary_sample(crowded, plan_for(crowded), require_primary=True)


if __name__ == "__main__":
    unittest.main()
