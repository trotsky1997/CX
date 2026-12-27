#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unit checks for honest declared-source inventory, never a bootstrap witness."""
from pathlib import Path
import tempfile
import unittest
import tomllib

from s40_native_cx_bootstrap_attempt import plan_inventory,root_inventory,source_rows,project_include_arguments


class InventoryTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.source=Path(self.tmp.name).resolve()
        (self.source/"packages/cx").mkdir(parents=True)
        (self.source/"src").mkdir()
        (self.source/"src/main.cpp").write_text("// identity fixture only\n")
        (self.source/"packages/cx/cx.toml").write_text('[package]\ncpp=29\n'
            '[requires]\nreflection=true\n[native]\nmodules=true\nsources=["src/main.cpp"]\n')
    def tearDown(self):self.tmp.cleanup()
    def selected(self,sources):
        return {"format":"cx-plan/1","status":"planned","target":"linux-x64",
                "roots":["cx"],"order":["cx"],"packages":{"cx":{"path":"packages/cx",
                    "role":"target","registry":None,"config":{"cpp":29,"requires":{"reflection":True},
                    "native":{"sources":sources,"modules":True}}}}}
    def test_fallback_is_not_complete(self):
        actual=root_inventory(self.source)
        self.assertEqual(actual["kind"],"authored-root-manifest-only")
        self.assertFalse(actual["complete"])
        self.assertEqual(actual["actions"][0]["source"],str(self.source/"src/main.cpp"))
    def test_real_plan_declaration_identity(self):
        actual=plan_inventory(self.source,self.selected(["src/main.cpp"]))
        self.assertEqual(actual["kind"],"canonical-cx-package-plan")
        self.assertTrue(actual["complete"])
        self.assertEqual(actual["actions"][0]["id"],"tu/cx/src/main.cpp")
        self.assertTrue(actual["packages"]["cx"]["requires"]["reflection"])
        self.assertTrue(actual["packages"]["cx"]["modules"])
    def test_missing_or_ambiguous_plan_is_not_complete(self):
        plan=self.selected(["src/main.cpp","src/missing.cpp"])
        self.assertFalse(plan_inventory(self.source,plan)["complete"])
        self.assertFalse(plan_inventory(self.source,self.selected(["src/main.cpp","src/main.cpp"]))["complete"])
        plan["order"]=["cx","cx"]
        self.assertEqual(plan_inventory(self.source,plan)["kind"],"authored-root-manifest-only")
    def test_outside_source_refused(self):
        with self.assertRaises(ValueError):
            source_rows(self.source,"cx",{"native":{"sources":["../outside.cpp"]}})
    def test_include_provenance_and_no_reclassification_by_runner(self):
        vendor=self.source/"third_party/include";vendor.mkdir(parents=True)
        self.assertEqual(project_include_arguments(self.source,{"includes":["third_party/include"]}),["-I",vendor])
        self.assertEqual(project_include_arguments(self.source,{"system-includes":["third_party/include"]}),["-isystem",vendor])
        for rel in ("/usr/include","../outside","third_party/../src"):
            with self.assertRaises(ValueError):
                project_include_arguments(self.source,{"includes":[rel]})
        (self.source/"alias").symlink_to(vendor)
        with self.assertRaises(ValueError):
            project_include_arguments(self.source,{"includes":["alias"]})
    def test_actual_authored_vendored_classification(self):
        source=Path(__file__).resolve().parents[1]
        for package,count in (("cx",621),("cx-analyzer",36)):
            with (source/"packages"/package/"cx.toml").open("rb") as f:
                manifest=tomllib.load(f)
            native=manifest["native"];common=native["common"]
            args=project_include_arguments(source,common)
            vendor=source/"third_party/include"
            self.assertIn(vendor,args)
            self.assertEqual(args[args.index(vendor)-1],"-I")
            self.assertNotIn("third_party/include",common.get("system-includes",[]))
            self.assertEqual(manifest["package"]["cpp"],29)
            self.assertEqual(len(native["sources"]),count)
            if package=="cx":
                self.assertEqual(len(manifest["dependencies"]),9)
                self.assertTrue(native["modules"])
                self.assertTrue(manifest["requires"]["reflection"] and manifest["requires"]["contracts"])
                self.assertEqual(len(manifest["requires"]["proposals"]),4)

if __name__=="__main__":unittest.main()
