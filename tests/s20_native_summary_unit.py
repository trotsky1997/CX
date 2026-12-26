#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure actual source-group trace and strict refusal shape guards."""
from pathlib import Path
import tempfile
import unittest

from s20_native_summary_cli import exact_rejection, NEGATIVE
from s20_native_summary_trace import summary_trace


class GroupProofGate(unittest.TestCase):
    def test_exact_order_sources_and_proof_output_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "sdk/bin/cxc"
            sources = [root / "provider.cpp", root / "main.cpp"]
            argv = [str(driver), "--backend=native", "--strict", "--strict-program",
                    f"--ownership-facts={root / 'ownership.json'}", f"--safety-report={root / 'safety.jsonl'}",
                    "-c", *map(str, sources), "-o", str(root / "combined.o")]
            def check(args):
                return summary_trace([{"exe": str(driver), "argv": args}], driver, root,
                                     sources, True, False, False, "app")
            self.assertEqual(check(argv)["sources"], sources)
            for bad in ([str(sources[1]) if a == str(sources[0]) else str(sources[0]) if a == str(sources[1]) else a for a in argv],
                        argv + ["--module-import=name=else.bmi"], argv + ["--linker=cxclinker"],
                        [a for a in argv if a != "--strict-program"],
                        [a.replace("ownership.json", "combined.o") for a in argv],
                        [a.replace("provider.cpp", "provider.o") for a in argv]):
                with self.assertRaises(AssertionError):
                    check(bad)

    def test_structured_source_refusal_requires_actual_code_and_source(self):
        root = Path("/workspace/test")
        cases = {row[0]: row for row in NEGATIVE}
        row = {"code": "CXN1003", "severity": "error", "source": str(root / "provider.cpp"),
               "line": 4, "column": 12, "message": "possibly uninitialized scalar read: local"}
        self.assertEqual(exact_rejection({"diagnostics": [row]}, cases["unsafe-provider"], root), [row])
        for key, changed in (("code", "CXN0001"), ("source", str(root / "main.cpp")), ("line", 5),
                             ("severity", "warning"), ("message", "different failure"), ("column", 0)):
            with self.assertRaises(AssertionError):
                exact_rejection({"diagnostics": [{**row, key: changed}]}, cases["unsafe-provider"], root)


if __name__ == "__main__":
    unittest.main()
