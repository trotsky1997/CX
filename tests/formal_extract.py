# SPDX-License-Identifier: Apache-2.0
"""Point CX_CXC at the hosted driver and CX_LEAN at a pinned Lean binary."""
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "support/formal"))
from extract import extract, rows
import kernel

SAT = (ROOT / "examples/formal/sat_add.cpp").read_text()
INDEX = (ROOT / "examples/formal/index.cpp").read_text()
SAT_SYMBOL = "math::sat_add(unsigned char, unsigned char)"
INDEX_SYMBOL = "lookup(int)"


class Extraction(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(prefix="CX 形式 ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.cxc = Path(os.environ["CX_CXC"]).resolve(strict=True)

    def case(self, text, symbol="f(unsigned char)", **binding):
        (self.root / "unit.cpp").write_text(text, encoding="utf-8")
        return extract(self.root, dict(source="unit.cpp", symbol=symbol, **binding),
                       self.cxc, self.root / "work")

    def prove(self, ir, tactics):
        statement = ir["leanStatement"]
        result = kernel.check_source(
            f"def Spec.extract : Prop := {statement}\n",
            f"import Spec\ntheorem Proofs.extract : Spec.extract := by\n  unfold Spec.extract\n  {tactics}\n",
            dict(statement="Spec.extract", theorem="Proofs.extract"),
            {"lean": Path(os.environ["CX_LEAN"]).resolve(strict=True)}, {}, expected=statement)
        self.assertEqual(result["status"], "passed", result)

    def test_real_cxc_saturating_add(self):
        ir = self.case(SAT, SAT_SYMBOL, spec="sat_add_u8")
        self.assertTrue(ir["ok"])
        self.assertEqual(ir["maximumEvidence"], "bound")
        self.assertIn("unsigned char math::sat_add", ir["compilerIR"]["body"])
        self.assertGreater(ir["compilerIR"]["expressionChecks"], 0)
        self.assertEqual(ir["differential"]["compared"], 65536)
        self.assertEqual(ir["differential"]["status"], "passed")
        self.assertEqual(rows(ir), bytes(min(a+b, 255) for a in range(256) for b in range(256)))
        promotions = [n for n in ir["instructions"] if n["op"] == "promote"]
        self.assertEqual([n["type"] for n in promotions], ["i32", "i32"])
        self.assertEqual([n["location"]["line"] for n in promotions], [3, 3])
        self.assertTrue(any(n["op"] == "narrow" and n["path"] for n in ir["instructions"]))
        self.prove(ir, "intros\n  split <;> omega")
        promotions[0]["type"] = "u8"
        with self.assertRaises(ValueError):
            rows(ir)

    def test_modulo_may_match_compiler_but_not_spec(self):
        bad = SAT.replace("int sum = a + b;", "int sum = static_cast<unsigned char>(a + b);")
        ir = self.case(bad, SAT_SYMBOL, spec="sat_add_u8")
        self.assertFalse(ir["ok"])
        self.assertEqual(ir["differential"]["status"], "passed")
        c = ir["counterexample"]
        self.assertEqual(c["inputs"], {"a": 1, "b": 255})
        self.assertEqual((c["kind"], c["expected"], c["actual"]), ("spec", 255, 0))

    def test_reject_undefined_or_lossy_input_before_execution(self):
        for expression, reason in (
                ("x + 1", "narrowing"), ("x - 1", "int range"),
                ("static_cast<unsigned char>(x << 32)", "shift"),
                ("static_cast<unsigned char>(2147483647 + x)", "int range"),
                ("100 / x", "divisor"), ("100 % x", "divisor")):
            with self.subTest(expression=expression):
                ir = self.case(f"unsigned char f(unsigned char x) {{ return {expression}; }}")
                self.assertFalse(ir["ok"])
                self.assertEqual(ir["counterexample"]["kind"], "domain")
                self.assertIn(reason, ir["counterexample"]["reason"])
                self.assertEqual(ir["differential"], {"status": "blocked", "compared": 0})

    def test_guarded_division_and_shift(self):
        text = """unsigned char f(unsigned char x) {
            bool ok = x != 0 && 100 / x < 3;
            return ok ? 0 : (x < 8 ? 128 >> x : 1);
        }"""
        ir = self.case(text)
        self.assertTrue(ir["ok"])
        self.assertEqual(rows(ir), bytes(0 if x and 100//x < 3 else 128 >> x if x < 8 else 1
                                         for x in range(256)))
        self.assertTrue(all("→" in g["proposition"] for g in ir["obligations"]
                            if g["kind"] in ("nonzero", "shift")))
        self.assertEqual(ir["digest"], self.case(text)["digest"])

    def test_strict_index(self):
        ir = self.case(INDEX, INDEX_SYMBOL)
        self.assertTrue(ir["ok"])
        self.assertTrue(ir["strict"]["accepted"])
        self.assertEqual(ir["coverage"]["inputs"], 100)
        self.assertEqual(ir["obligations"][-1]["kind"], "bounds")
        self.prove(ir, "omega")
        for old, new, witness, value in [("200", "199", 99, 199), ("100", "101", 100, 201)]:
            with self.subTest(new=new):
                bad = self.case(INDEX.replace(old, new), INDEX_SYMBOL)
                self.assertFalse(bad["ok"])
                self.assertEqual(bad["strict"]["diagnostic"], "CX3003")
                self.assertNotEqual(ir["digest"], bad["digest"])
                c = bad["counterexample"]
                self.assertEqual((c["inputs"], c["actual"]), ({"i": witness}, value))
                self.assertEqual(c["location"]["line"], 3)

    def test_reject_unknowns_and_invalidated_guards(self):
        for source in (INDEX.replace("return data", "{ ++i; return data").replace("];", "]; }"),
                       INDEX.replace("return data", "{ mutate(i); return data").replace("];", "]; }"),
                       INDEX.replace("int data", "int &ref = i; int data"),
                       INDEX.replace("i < 100", "i <= 100"), INDEX.replace("0 <= i && ", ""),
                       INDEX.replace("i < 100", "i < external()"), INDEX + INDEX,
                       "#define X 0\n" + INDEX, INDEX.replace("int i", "float i")):
            with self.subTest(source=source), self.assertRaises(ValueError):
                self.case(source, INDEX_SYMBOL)
        for setting in (dict(symbol="other(int)"), dict(symbol=INDEX_SYMBOL, spec="sat_add_u8"),
                        dict(symbol=INDEX_SYMBOL, defines=["x=1"])):
            with self.assertRaises(ValueError):
                self.case(INDEX, **setting)


if __name__ == "__main__":
    unittest.main()
