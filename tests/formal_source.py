#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the installed cx formal CLI with CX_LEAN_HOME, CX_CXC and optional CX."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
INDEX = (ROOT / "examples/formal/index.cpp").read_text(encoding="utf-8")
# Independently reviewed. Do not copy the extractor's output into the project.
SPEC = """namespace Spec
def access : Prop :=
  ∀ i : Int,
    ((0 ≤ i ∧ i < 100) → 2 * i ≤ 2147483647) ∧
    ((0 ≤ i ∧ i < 100) → 2 * i + 1 ≤ 2147483647) ∧
    ((0 ≤ i ∧ i < 100) → 0 ≤ 2 * i + 1 ∧ 2 * i + 1 < 200)
def weak : Prop := ∀ i : Int, i ≤ i
end Spec
"""
PROOFS = """import Spec
namespace Proofs
theorem access : Spec.access := by
  unfold Spec.access
  omega
theorem weak : Spec.weak := by
  unfold Spec.weak
  omega
end Proofs
"""


def obligation(name, minimum="source", source="lookup.cpp", symbol="lookup(int)"):
    return f"""
[[obligation]]
id = "index.{name}"
statement = "Spec.{name}"
theorem = "Proofs.{name}"
minimum = "{minimum}"

[obligation.binding]
target = "demo"
source = "{source}"
symbol = "{symbol}"
"""


class FormalSource(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        exe = "cx.exe" if os.name == "nt" else "cx"
        cls.cx = Path(os.environ.get("CX", ROOT / "bin" / exe)).resolve(strict=True)
        cls.cxc = Path(os.environ["CX_CXC"]).resolve(strict=True)
        lean = Path(os.environ["CX_LEAN_HOME"]).resolve(strict=True)
        cls.env = dict(os.environ, CX_LEAN_HOME=str(lean), CX_CXC=str(cls.cxc))

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="CX 源码 ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.formal = self.root / "formal"
        self.put("cx.toml", '[package]\nname = "demo"\n')
        self.cli("init")
        self.put("formal/Spec.lean", SPEC)
        self.put("formal/Proofs.lean", PROOFS)

    def put(self, relative, text):
        (self.root / relative).write_text(text, encoding="utf-8")

    def cli(self, action, *options, fail=False):
        command = [self.cx, "formal", action, *options, "--json"]
        if action != "init":
            command.extend(("--cxc", self.cxc))
        proc = subprocess.run(command, cwd=self.root, env=self.env, capture_output=True,
                              text=True, encoding="utf-8", timeout=240)
        detail = (command, proc.stdout[:4000], proc.stderr[:2000])
        self.assertEqual(proc.returncode, int(fail), detail)
        report = json.loads(proc.stdout)
        self.assertEqual(report["exitCode"], proc.returncode, detail)
        self.assertIs(report["ok"], not fail, detail)
        if action == "check":
            self.assertEqual(report["format"], "cx-formal-check/1", detail)
        return report

    def configure(self, *entries):
        self.put("formal/obligations.toml", "version = 1\n" + "".join(entries))
        self.cli("lock", "--review-bindings")

    def test_header_and_build_flags_require_explicit_review(self):
        self.put("config.hpp", "#define OFFSET 1\n")
        self.put("offset.cpp", '#include "config.hpp"\nint offset(int i) { return i + OFFSET; }\n')
        entry = obligation("weak", "bound", "offset.cpp", "offset(int)")
        self.put("formal/obligations.toml", "version = 1\n" + entry)
        self.cli("lock")
        reviews = self.formal / "bindings.lock"
        blocked, = self.cli("check", fail=True)["results"]
        self.assertEqual((blocked["status"], blocked["achieved"]), ("blocked", "model"))
        self.assertFalse(reviews.exists())
        self.cli("lock", "--review-bindings")
        initial = reviews.read_bytes()
        bound, = self.cli("check", "--locked", "--offline")["results"]
        self.assertEqual((bound["status"], bound["achieved"]), ("passed", "bound"))
        self.assertEqual(bound["bindingDigest"], json.loads(initial)["records"]["index.weak"]["digest"])

        # Even a change that disappears in preprocessing invalidates the receipt.
        self.put("config.hpp", "#define OFFSET 1\n// revised header\n")
        self.cli("lock")
        stale, = self.cli("check", fail=True)["results"]
        self.assertEqual((stale["status"], stale["achieved"]), ("stale", "model"))
        self.assertEqual(stale["diagnostics"][0]["code"], "CXF103")
        self.assertIn("config.hpp", stale["changedInputs"])
        self.assertNotEqual(stale["bindingDigest"], bound["bindingDigest"])
        self.put("config.hpp", "#define OFFSET 1\n")
        drift, = self.cli("check", "--define", "UNUSED=1", fail=True)["results"]
        self.assertEqual(drift["status"], "stale")
        self.assertNotEqual(drift["build"]["flags"], bound["build"]["flags"])
        self.assertNotEqual(drift["bindingDigest"], bound["bindingDigest"])
        self.assertEqual(initial, reviews.read_bytes())

    def test_source_requires_the_extracted_proposition(self):
        self.put("lookup.cpp", INDEX)
        self.configure(obligation("access"), obligation("weak"))
        ir = self.cli("extract", "--id", "index.access")["ir"]
        self.assertTrue(ir["strict"]["accepted"])
        self.assertEqual(ir["coverage"]["inputs"], 100)
        self.assertEqual(ir["signature"], "lookup(int)")
        self.assertEqual(ir["obligations"][-1]["kind"], "bounds")
        selected = self.cli("check", "--id", "index.access")
        self.assertEqual(selected["selection"], "subset")
        passing, = selected["results"]
        self.assertEqual(passing["achieved"], "source")
        results = self.cli("check", "--locked", "--offline", fail=True)["results"]
        self.assertEqual(len(results), 2)
        by_id = {row["id"]: row for row in results}
        exact, weak = by_id["index.access"], by_id["index.weak"]
        self.assertEqual((exact["status"], exact["achieved"]), ("passed", "source"), exact)
        self.assertEqual(exact["bindingDigest"], passing["bindingDigest"])
        self.assertEqual(exact["irDigest"], ir["digest"])
        self.assertEqual(weak["irDigest"], ir["digest"])
        self.assertEqual((weak["status"], weak["achieved"]), ("failed", "bound"), weak)
        self.assertEqual(weak["diagnostics"][0]["code"], "CXF101")

    def test_counterexample_and_tampered_replay(self):
        self.put("lookup.cpp", INDEX.replace("[200]", "[199]"))
        self.configure(obligation("access"))
        selected = ("--id", "index.access")
        ir = self.cli("extract", *selected, fail=True)["ir"]
        self.assertEqual(ir["strict"]["diagnostic"], "CX3003")
        witness = self.cli("counterexample", *selected, "--seed", "42")["counterexample"]
        self.assertEqual(witness["irDigest"], ir["digest"])
        self.assertEqual(witness["kind"], "bounds")
        self.assertEqual(witness["inputs"], {"i": 99})
        self.assertEqual(witness["actual"], 199)
        self.assertEqual(witness["cpp"], {"status": "blocked", "compared": 0})
        recorded = ".cx/formal/counterexamples/index.access.json"
        self.assertEqual(witness["replay"][-1], recorded)
        self.assertEqual(json.loads((self.root / recorded).read_bytes()), witness)
        checked = self.cli(*witness["replay"][2:])
        self.assertTrue(checked["replayed"])
        self.assertEqual(checked["counterexample"], witness)
        witness["inputs"]["i"] = 98
        self.put("witness.json", json.dumps(witness))
        stale = self.cli("counterexample", *selected, "--seed", "42", "--replay", "witness.json", fail=True)
        self.assertEqual(stale["status"], "stale", stale)


if __name__ == "__main__":
    unittest.main()
