#!/usr/bin/env python3
"""Actual native pointer states and stack-address observations through public CX queries."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

FIXTURE = Path(__file__).resolve().parent / "fixtures" / "cxanalyzer-transfer-range-query.cpp"

class PublicPointerLifetime(unittest.TestCase):
    def test_actual_producer_to_cli(self):
        with tempfile.TemporaryDirectory(prefix="cx-native-nullness-") as tmp:
            root = Path(tmp)
            source = root / "pointer.cpp"
            source.write_bytes(FIXTURE.read_bytes())
            facts = root / "facts.json"
            produced = subprocess.run(
                [CXC, "--backend=native", "--compile-device=cpu", "-std=c++23",
                 "-fsyntax-only", "--compile-facts", str(facts), str(source)],
                cwd=root, capture_output=True, text=True, timeout=60)
            self.assertEqual(produced.returncode, 0, produced.stderr)
            report = json.loads(facts.read_text())
            self.assertEqual(report["factsSchema"], "cxc.lowir-facts.v1")
            original = next(f for f in report["functions"] if f["name"] == "nonadjacent_copy")
            stage = original["pointerNullness"]
            self.assertEqual(stage["status"], "computed")
            self.assertIs(stage["completed"], True)
            self.assertTrue(any(row["state"] == 0 for row in stage["rows"]))
            self.assertTrue(any(row["state"] == 2 for row in stage["rows"]))
            query = root / "query.json"
            def run(filters):
                query.write_text(json.dumps({"kind": "ranges", "function": "nonadjacent_copy",
                                             **filters}))
                result = subprocess.run(
                    [CX, "inspect", "analyzer", "query", "--facts", str(facts), "--source", str(source),
                     "--query", str(query), "--json"], cwd=root, capture_output=True,
                    text=True, timeout=60)
                self.assertEqual(result.returncode, 0, result.stderr)
                out = json.loads(result.stdout)
                self.assertEqual(len(out["functions"]), 1)
                self.assertIs(out["typeCompatibilityInferred"], False)
                return out, out["functions"][0]
            out, entry = run({})
            self.assertEqual(out["status"], "reported-subset")
            self.assertEqual(entry["pointerNullness"], stage["rows"])
            self.assertEqual(entry["nullBranchEdges"], original["nullBranchEdges"])
            self.assertEqual(entry["coverage"]["pointerNullness"],
                             {"status": "computed", "truncated": False})
            # Use actual IDs and states, not assumed numbering.
            for state in (0, 2):
                row = next(row for row in stage["rows"] if row["state"] == state)
                _, entry = run({"temp": row["temporary"]})
                self.assertEqual(entry["pointerNullness"], [row])
            _, entry = run({"temp": 4294967295})
            self.assertEqual(entry["pointerNullness"], [])
            self.assertEqual(entry["coverage"]["pointerNullness"]["status"], "computed")

    def test_actual_stack_address_timeline(self):
        fixture = FIXTURE.parent / "cxanalyzer-stack-address-timeline.cpp"
        with tempfile.TemporaryDirectory(prefix="cx-native-stack-address-") as tmp:
            root = Path(tmp)
            source = root / "stack.cpp"
            source.write_bytes(fixture.read_bytes())
            facts = root / "facts.json"
            produced = subprocess.run(
                [CXC, "--backend=native", "--compile-device=cpu", "-std=c++23",
                 "-fsyntax-only", "--compile-facts", str(facts), str(source)],
                cwd=root, capture_output=True, text=True, timeout=60)
            self.assertEqual(produced.returncode, 0, produced.stderr)
            report = json.loads(facts.read_text())
            self.assertEqual(report["factsSchema"], "cxc.lowir-facts.v1")
            query = root / "query.json"
            def run(name, filters):
                query.write_text(json.dumps({"kind": "lifetimeTimeline", "function": name,
                                             **filters}))
                result = subprocess.run(
                    [CX, "inspect", "analyzer", "query", "--facts", str(facts), "--source", str(source),
                     "--query", str(query), "--json"], cwd=root, capture_output=True,
                    text=True, timeout=60)
                self.assertEqual(result.returncode, 0, result.stderr)
                out = json.loads(result.stdout)
                self.assertIs(out["orderingInferred"], False)
                events = [e for e in out["events"] if e["stage"] == "stackAddressStores"]
                coverage = next(c for c in out["coverage"] if c["stage"] == "stackAddressStores")
                return events, coverage
            for name, destination in (("store_global", 0), ("store_unknown", 1), ("no_store", None)):
                with self.subTest(function=name):
                    original = next(f for f in report["functions"] if f["name"] == name)
                    rows = original["stackAddressStores"]
                    events, coverage = run(name, {})
                    self.assertEqual([e["record"] for e in events], rows)
                    self.assertEqual([e["recordIndex"] for e in events], list(range(len(rows))))
                    self.assertEqual(coverage["status"], "reported")
                    self.assertEqual(coverage["recordCount"], len(rows))
                    if destination is None:
                        self.assertEqual(rows, [])
                        continue
                    self.assertEqual(len(rows), 1)
                    row = rows[0]
                    self.assertEqual(row["destination"], destination)
                    self.assertEqual(row["symbol"] is None, destination == 1)
                    self.assertNotEqual(row["valueTemp"], row["addressTemp"])
                    events, coverage = run(name, {"temp": row["valueTemp"], "slot": row["slot"]})
                    self.assertEqual([e["record"] for e in events], [row])
                    self.assertEqual(coverage["recordCount"], 1)
                    events, coverage = run(name, {"temp": row["addressTemp"]})
                    self.assertEqual(events, [])
                    self.assertEqual(coverage["recordCount"], 1)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    args, remaining = parser.parse_known_args()
    CX = str(args.cx.resolve())
    CXC = str(args.cxc.resolve())
    unittest.main(argv=[__file__, *remaining])
