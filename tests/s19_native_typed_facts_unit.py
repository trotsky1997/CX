#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure observation guard tests; no simulated compiler or accepted typed artifact."""
import copy
from pathlib import Path
import tempfile
import unittest

from s19_native_typed_facts_cli import zero_work_stats, no_report_keys
from s19_native_typed_facts_trace import facts_trace
from s19_native_typed_facts_observe import diagnostic_observation


class NativeFactsGate(unittest.TestCase):
    def test_demand_is_per_actual_compiler_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "sdk/bin/cxc"
            provider = root / "provider.cppm"
            consumer = root / "main.cpp"
            a = [str(driver), "--backend=native", "-c", str(provider), "-o", str(root / "provider.o")]
            b = [str(driver), "--backend=native", "-c", str(consumer), "-o", str(root / "consumer.o"),
                 f"--typed-facts={root / 'typed.json'}", f"--diagnostic-facts={root / 'diagnostic.json'}"]
            def check(argv):
                return facts_trace([{"exe": str(driver), "argv": a}, {"exe": str(driver), "argv": argv}],
                                   driver, root, {consumer}, [provider, consumer], 0, 0, "app")
            self.assertIsNone(check(b)[0]["facts"])
            self.assertEqual(check(b)[1]["facts"], root / "typed.json")
            for changed in (b[:-1], b + [b[-1]], b + ["--linker=cxclinker"]):
                with self.assertRaises(AssertionError):
                    check(changed)
            self.assertTrue(no_report_keys({"source": "main.cpp"}))
            self.assertFalse(no_report_keys({"typedFacts": None}))
            self.assertFalse(no_report_keys({"diagnosticFacts": []}))

    def test_actual_stats_zero_requires_all_fields(self):
        prefix = "cppgm typed facts stats /src/main.cpp: "
        line = prefix + "requested=0 walk_nodes=0 type_requests=0 type_rows=0 entity_requests=0 entity_rows=0"
        self.assertEqual(len(zero_work_stats(line)), 6)
        for invalid in (line.replace("walk_nodes=0", "walk_nodes=1"), line.replace("type_rows=0", ""),
                        line.replace("requested=0", "requested=1"), line + "\n" + line):
            with self.assertRaises(AssertionError):
                zero_work_stats(invalid)

    def test_source_range_cannot_be_invented_or_misbound(self):
        # Inert rejected diagnostic metadata only; never claims a compiler ran.
        source = Path("/workspace/fixture/main.cpp")
        loc = {"file": str(source), "line": 4, "column": 12, "system": False}
        end = {**loc, "column": 23}
        row = {"severity": "error", "code": None, "message": "undeclared name", "stage": "semantic",
               "location": loc, "range": {"source": "written-token", "start": loc, "end": end, "endInclusive": True}}
        report = {"schema": "cxc.native-diagnostic-facts.v1", "scope": "native-production-diagnostics-v1",
                  "accepted": False, "complete": True, "frontend": "CXCfronted", "target": "linux-x64",
                  "source": str(source), "diagnosticCount": 1, "omittedDiagnostics": 0,
                  "locationQueries": 1, "rangeQueries": 1, "diagnostics": [row]}
        self.assertEqual(diagnostic_observation(report, source, False, None, 4, 12, "undeclared name"), [row])
        for mutate in (lambda r: r["diagnostics"][0]["range"]["end"].update(column=24),
                       lambda r: r["diagnostics"][0].update(code="guessed"),
                       lambda r: r["diagnostics"][0].update(range=None),
                       lambda r: r["diagnostics"][0]["location"].update(file="/wrong/main.cpp")):
            changed = copy.deepcopy(report)
            mutate(changed)
            with self.assertRaises(AssertionError):
                diagnostic_observation(changed, source, False, None, 4, 12, "undeclared name")


if __name__ == "__main__":
    unittest.main()
