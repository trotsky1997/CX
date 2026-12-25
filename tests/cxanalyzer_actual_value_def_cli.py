#!/usr/bin/env python3
"""Public memoryRegions projection of actual native use-def and LowIR type rows."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

FIXTURE = Path(__file__).resolve().parent / "fixtures" / "cxanalyzer-local-init-partitions.cpp"

class PublicValueFacts(unittest.TestCase):
    def test_actual_value_def_and_types(self):
        with tempfile.TemporaryDirectory(prefix="cx-native-value-facts-") as tmp:
            root = Path(tmp)
            source = root / "locals.cpp"
            source.write_bytes(FIXTURE.read_bytes())
            facts = root / "facts.json"
            p = subprocess.run(
                [CXC, "--backend=native", "--compile-device=cpu", "-std=c++23",
                 "-fsyntax-only", "--compile-facts", str(facts), str(source)],
                cwd=root, capture_output=True, text=True, timeout=60)
            self.assertEqual(p.returncode, 0, p.stderr)
            report = json.loads(facts.read_text())
            self.assertEqual(report["factsSchema"], "cxc.lowir-facts.v1")
            query = root / "query.json"
            def run(name, filters):
                query.write_text(json.dumps({"kind": "memoryRegions", "function": name,
                                             **filters}))
                p = subprocess.run(
                    [CX, "inspect", "analyzer", "query", "--facts", str(facts), "--source", str(source),
                     "--query", str(query), "--json"], cwd=root, capture_output=True,
                    text=True, timeout=60)
                self.assertEqual(p.returncode, 0, p.stderr)
                q = json.loads(p.stdout)
                self.assertEqual(q["status"], "reported-subset")
                self.assertIs(q["provesNoAlias"], False)
                self.assertEqual(len(q["functions"]), 1)
                self.assertEqual(len(q["coverage"]), 1)
                return q["functions"][0], q["coverage"][0]
            def original(name):
                return next(f for f in report["functions"] if f["name"] == name)

            clean = original("clean_locals")
            use = clean["useDef"]
            types = clean["types"]
            self.assertEqual(use["status"], "computed")
            self.assertIs(use["completed"], True)
            self.assertEqual(types["status"], "computed")
            self.assertIs(types["cpuOnly"], True)
            use_scope = {k: use[k] for k in ("status", "completed", "requested", "device",
                         "attempted", "fallback", "instructionIds", "parameterIds") if k in use}
            type_scope = {k: types[k] for k in ("status", "device", "cpuOnly", "completed",
                          "message") if k in types}
            entry, coverage = run("clean_locals", {})
            self.assertEqual(entry["useDef"], use["uses"])
            self.assertEqual(entry["lowirValueTypes"], types["rows"])
            self.assertEqual(coverage["useDef"], "computed")
            self.assertEqual(coverage["lowirValueTypes"], "computed")
            self.assertEqual(coverage["useDefDetails"], use_scope)
            self.assertEqual(coverage["lowirValueTypesDetails"], type_scope)

            param = next(r for r in use["uses"] if r["definitionKind"] == "parameter")
            self.assertIsNone(param["definition"])
            entry, coverage = run("clean_locals", {"instruction": param["instruction"]})
            self.assertEqual(entry["useDef"], [r for r in use["uses"] if r["instruction"] == param["instruction"]])
            entry, _ = run("clean_locals", {"instruction": param["instruction"], "definition": 0})
            self.assertEqual(entry["useDef"], [r for r in use["uses"] if
                             r["instruction"] == param["instruction"] and
                             r["definitionKind"] == "instruction" and r["definition"] == 0])
            definition = next(r for r in use["uses"] if r["definitionKind"] == "instruction")
            entry, coverage = run("clean_locals", {"instruction": definition["instruction"],
                                                  "definition": definition["definition"]})
            self.assertEqual(entry["useDef"], [r for r in use["uses"] if
                             r["instruction"] == definition["instruction"] and
                             r["definitionKind"] == "instruction" and
                             r["definition"] == definition["definition"]])
            self.assertEqual(coverage["useDefDetails"], use_scope)

            self.assertTrue(any(r["source"] == "temporary" and r["index"] == 0 for r in types["rows"]))
            self.assertTrue(any(r["source"] == "slot" and r["index"] == 0 for r in types["rows"]))
            for key in ("temporary", "slot"):
                entry, coverage = run("clean_locals", {key: 0})
                self.assertEqual(entry["lowirValueTypes"], [r for r in types["rows"]
                                 if r["source"] == key and r["index"] == 0])
                self.assertEqual(entry["useDef"], [])
                self.assertEqual(coverage["lowirValueTypesDetails"], type_scope)
            entry, _ = run("clean_locals", {"temporary": 0, "slot": 0})
            self.assertEqual(entry["lowirValueTypes"], [])
            pointer_types = original("unknown_local")["types"]
            ptr = next(r for r in pointer_types["rows"] if r["kind"] == "ptr" and r["source"] == "temporary")
            self.assertIs(ptr["integerQuery"]["supported"], False)
            entry, _ = run("unknown_local", {"temporary": ptr["index"]})
            self.assertEqual(entry["lowirValueTypes"], [ptr])

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    args, remaining = parser.parse_known_args()
    CX = str(args.cx.resolve())
    CXC = str(args.cxc.resolve())
    unittest.main(argv=[__file__, *remaining])
