#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate probe ordering, exact flag scope and invalid dependency declarations."""
from pathlib import Path
import tempfile
import unittest

from s40_native_cx_action_probe import inventory, module_arguments, ordinary_language_arguments, outcomes, select_actions
from s40_native_manifest_loader import digest, verify_inputs


class ActionProbeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve()
        (self.root / "include").mkdir()
        self.write("base.cppm", "export module demo.base;\n")
        self.write("app.cppm", "export module demo.app;\nexport import demo.base;\n")
        self.write("shared.cpp", "int shared() { return 1; }\n")

        def package(name, dependencies):
            interface = name + ".cppm"
            return {"cpp": 29, "exports": ["demo." + name], "dependencies": dependencies,
                    "requires": {"reflection": True}, "native": {"sources": ["shared.cpp", interface],
                    "modules": True, "moduleInterfaces": {interface: "PUBLIC"},
                    "common": {"includes": ["include"], "flags": ["-Wall"], "defines": ["OWNER=" + name]}}}

        self.models = {"app": package("app", {"base": "workspace"}), "base": package("base", {})}

    def write(self, name, text):
        (self.root / name).write_text(text)

    def test_order_and_identity(self):
        rows = inventory(self.root, self.models)
        self.assertEqual([r["id"] for r in rows],
                         ["tu/base/base.cppm", "tu/app/app.cppm", "tu/app/shared.cpp", "tu/base/shared.cpp"])
        self.assertEqual(rows[1]["imports"], ["demo.base"])
        self.assertEqual(rows[2]["source"], rows[3]["source"])
        for row in rows:
            self.assertEqual(row["options"], ["-Wall", "-DOWNER=" + row["target"], "-I", str(self.root / "include")])
            self.assertEqual(row["edition"], 29)
            self.assertTrue(row["requirements"]["reflection"])

    def test_prior_outcomes_and_retry_selection(self):
        self.write("prior.jsonl", '{"id":"first","status":"compiled"}\n'
                   '{"id":"second","status":"compile-error"}\n'
                   '{"id":"third","status":"compiled-incomplete-dependencies"}\n')
        states = outcomes(self.root / "prior.jsonl")
        self.assertEqual(states["third"], "compiled-incomplete-dependencies")
        rows = inventory(self.root, self.models)
        self.assertEqual(select_actions(rows, set(), False, set()), rows)
        # The app's failed import requires the base BMI to be built again.
        # The two actions on shared.cpp belong to different packages.
        self.assertEqual(select_actions(rows, set(), False, {rows[0]["id"], rows[2]["id"]}),
                         [rows[0], rows[1], rows[3]])
        self.write("prior.jsonl", '{"id":"x","status":"compiled"}\n{"id":"x","status":"compile-error"}\n')
        with self.assertRaisesRegex(AssertionError, "duplicate prior outcome"):
            outcomes(self.root / "prior.jsonl")

    def test_external_headers_and_module_edges(self):
        external = self.root / "external"
        external.mkdir()
        rows = inventory(self.root, self.models, [external])
        for row in rows:
            self.assertEqual(row["options"].count("-I" + str(external)), 1)
        base = self.root / "base.bmi"
        selected = {"demo.base": {"path": base}}
        args = module_arguments(rows[1], self.root, selected)
        self.assertIn("--module-provider=demo.app", args)
        self.assertIn("--module-import=demo.base=" + str(base), args)
        self.assertIn("--module-ordinary", args)
        self.assertFalse(any(a.startswith("--module-import-facts") for a in args))
        importer = dict(rows[2], imports=["demo.base"])
        self.assertEqual(module_arguments(importer, self.root, selected), [
            "--module-ordinary", "--module-import-facts=" + str(self.root / "imports.json"),
            "--module-import=demo.base=" + str(base)])
        self.assertEqual(module_arguments(rows[2], self.root, selected), [])

    def test_ordinary_requirements(self):
        common=["-D__CX_NATIVE_SYSTEM_ABI__=1", "-fno-strict-aliasing"]
        self.assertEqual(ordinary_language_arguments({}),common)
        self.assertEqual(ordinary_language_arguments({"reflection":True}),common+["-freflection"])
        flags=ordinary_language_arguments({"reflection":True,"contracts":True,"proposals":["P2688R7","P2841R7"]})
        self.assertEqual(flags,common+["-fpattern-matching","-freflection","-fcontracts",
                                       "-fcontract-evaluation-semantic=enforce"])

    def test_embedded_schema_identity(self):
        def entry(path):
            s = path.stat()
            return {"path": str(path), "bytes": s.st_size, "device": s.st_dev, "inode": s.st_ino,
                    "sha256": digest(path)}

        self.write("schema.json", "{}")
        schema = self.root / "schema.json"
        rows = [entry(self.root / "shared.cpp"), entry(self.root / "include/../schema.json")]
        facts = {"inputs": rows, "source": rows[0]["path"], "inputIdentities": 2,
                 "inputBytes": sum(r["bytes"] for r in rows), "resourceInputs": [1],
                 "resourceEmbed": True, "complete": True, "cacheable": True, "volatileTime": False}
        verify_inputs(facts, schema)
        verify_inputs({**facts, "inputs": rows + [entry(self.root / "include/../shared.cpp")]}, schema)
        with self.assertRaises(AssertionError):
            verify_inputs({**facts, "inputIdentities": 3}, schema)
        for change in ({"resourceInputs": []}, {"resourceInputs": [True]}, {"resourceInputs": [0]},
                       {"resourceInputs": [1, 1]}, {"resourceInputs": [-1]}, {"resourceInputs": [2]},
                       {"cacheable": False}, {"volatileTime": True}, {"complete": False}):
            with self.subTest(change=change), self.assertRaises(AssertionError):
                verify_inputs({**facts, **change}, schema)
        self.write("schema.json", "[]")
        with self.assertRaises(AssertionError):
            verify_inputs(facts, schema)

    def test_missing_provider(self):
        self.write("app.cppm", "export module demo.app;\nexport import demo.unknown;\n")
        with self.assertRaises(AssertionError):
            inventory(self.root, self.models)

    def test_import_cycle(self):
        self.models["base"]["dependencies"]["app"] = "workspace"
        self.write("base.cppm", "export module demo.base;\nexport import demo.app;\n")
        with self.assertRaisesRegex(AssertionError, "cycle"):
            inventory(self.root, self.models)

    def test_duplicate_source_within_one_package(self):
        self.models["app"]["native"]["sources"].append("shared.cpp")
        with self.assertRaises(ValueError):
            inventory(self.root, self.models)

    def test_unsupported_options(self):
        self.models["app"]["native"]["common"]["flags"].append("-std=c++20")
        with self.assertRaisesRegex(AssertionError, "flags"):
            inventory(self.root, self.models)

    def test_undeclared_interface(self):
        self.models["app"]["native"]["moduleInterfaces"] = {}
        with self.assertRaises(AssertionError):
            inventory(self.root, self.models)


if __name__ == "__main__":
    unittest.main()
