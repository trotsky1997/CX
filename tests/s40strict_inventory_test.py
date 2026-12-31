#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Historical CX G0 projection and drift controls. No compiler or receipt command is run."""
from collections import Counter
import copy
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
import s40strict_inventory as g0


class InventoryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        prefix = ROOT / "docs/drafts"
        cls.raw = (prefix/"s40strict-cx-g0-inputs.json").read_bytes()
        data = json.loads(cls.raw)
        cls.w = data["baseline"]
        cls.strict = data["strict"]
        cls.report = json.loads((prefix/"s40strict-cx-g0.json").read_bytes())

    def test_frozen_lineage(self):
        self.assertEqual(self.raw, g0.inputs_wire(self.w, self.strict))
        self.assertEqual(g0.compare(ROOT,self.w,self.strict), self.report)
        self.assertFalse(self.report["grantsReuse"])
        self.assertFalse(self.report["strictProductAccepted"])
        self.assertEqual(self.strict["attempted"],1)
        self.assertEqual(self.strict["unattempted"],957)
        self.assertEqual(self.strict["rejected"],1)
        self.assertEqual([s["changedActionsFromW"] for s in self.report["snapshots"]], [0,8,22,22])
        self.assertEqual([s.get("changedActions") for s in self.report["snapshots"][1:]], [8,14,2])
        for marker in (b"/home/",b"/Users/",b"/var/tmp/",b"/private/",b"/tmp/"):
            self.assertNotIn(marker,self.raw)
            self.assertNotIn(marker,g0.encode(self.report))

    def test_no_cross_package_collapse(self):
        units = self.w["actions"]
        by_source = Counter(g0.source_path(u) for u in units)
        self.assertEqual(Counter(by_source.values()), {1:908,2:25})
        self.assertEqual(len({u["id"] for u in units}),958)
        self.assertEqual(len({u["receiptRowSha256"] for u in units}),958)
        for row in units:
            paths = [self.w["inputs"][i]["path"] for i in row["inputIds"]]
            self.assertEqual(paths.count(g0.source_path(row)),1)
        altered = dict(self.w,actions=list({g0.source_path(u):u for u in units}.values()))
        with self.assertRaisesRegex(ValueError,"frozen"):
            g0.inputs_wire(altered,self.strict)

    def test_selected_platform_and_source_order(self):
        files = {p["manifest"]:g0.git(ROOT,"show",g0.STAGES[0][1]+":"+p["manifest"]) for p in self.w["packages"]}
        g0.check_manifests(self.w, files)
        name = "packages/cx-ipc/cx.toml"
        altered = dict(files)
        altered[name] = files[name].replace(b"[target.linux.native]",b"[target.other.native]")
        with self.assertRaisesRegex(ValueError,"cx-ipc"):
            g0.check_manifests(self.w, altered)
        changed = list(self.w["actions"])
        changed[0], changed[1] = changed[1], changed[0]
        with self.assertRaisesRegex(ValueError,"ordered"):
            g0.check_manifests(dict(self.w,actions=changed),files)

    def test_no_relabelled_source_or_attempt(self):
        for key, value in (("productAccepted",True),("stage","S40"),("attempted",958),("reused",1)):
            with self.assertRaisesRegex(ValueError,"frozen"):
                g0.inputs_wire(self.w,dict(self.strict,**{key:value}))
        for key in ("receiptRowSha256","inputIds"):
            altered = copy.deepcopy(self.w)
            altered["actions"][0][key] = altered["actions"][1][key]
            with self.assertRaisesRegex(ValueError,"frozen"):
                g0.inputs_wire(altered,self.strict)
        altered = copy.deepcopy(self.w)
        altered["inputs"][0]["sha256"] = "0"*64
        with self.assertRaisesRegex(ValueError,"frozen"):
            g0.inputs_wire(altered,self.strict)

    def test_import_order_and_visibility(self):
        units = {r["id"]:r for r in self.w["actions"]}
        schedule = list(units)
        for movement in self.strict["scheduledOrderChanges"]:
            self.assertEqual(schedule[movement["position"]], movement["authored"])
            schedule[movement["position"]] = movement["scheduled"]
        self.assertEqual(len(schedule),len(set(schedule)))
        seen = set()
        for key in schedule:
            module = units[key].get("module")
            if module:
                self.assertTrue({e["name"] for e in module["imports"]} <= seen)
                seen.add(module["name"])
        self.assertEqual(len(seen),20)
        row = next(r for r in units.values() if r["id"].endswith("/model.capnp.bound_stream.cppm"))
        data = g0.git(ROOT,"show",g0.STAGES[-1][1]+":"+g0.source_path(row))
        g0.declarations(row,data)
        with self.assertRaisesRegex(ValueError,"module declaration"):
            g0.declarations(row,data.replace(b"export import",b"import",1))
        with self.assertRaisesRegex(ValueError,"module declaration"):
            g0.declarations(row,data.replace(b"import cx.model.capnp.stream;",b"import cx.other;"))

    def test_unreviewed_path_not_covered_by_adjacent_reason(self):
        with self.assertRaisesRegex(ValueError,"review production delta"):
            g0.delta("S40strict",{},{"src/commands2.cpp":"unreviewed"},{},{},[],{})
        for path in ("../cross", "a/../outside", "/absolute", "a//b", "a\\b", "."):
            with self.assertRaises(ValueError):
                g0.relative(path)


if __name__ == "__main__":
    unittest.main()
