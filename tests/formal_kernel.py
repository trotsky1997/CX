# SPDX-License-Identifier: Apache-2.0
"""Run with CX_LEAN_HOME=/absolute/toolchain/prefix python tests/formal_kernel.py."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support/formal"))
import kernel

ROW = {"statement": "Spec.goal", "theorem": "Proofs.goal"}
SPEC = "def Spec.goal : Prop := True\n"
PROOF = "import Spec\ntheorem Proofs.goal : Spec.goal := True.intro\n"


class KernelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.environ.get("CX_LEAN_HOME"):
            binary = "lean.exe" if os.name == "nt" else "lean"
            lean = Path(os.environ["CX_LEAN_HOME"]) / "bin" / binary
        elif os.environ.get("CX_LEAN"):
            lean = Path(os.environ["CX_LEAN"])
        else:
            raise RuntimeError("set CX_LEAN_HOME to a Lean 4.19.0 installation")
        cls.tools = {"lean": lean.resolve(strict=True)}

    def run_case(self, status, spec=SPEC, proof=PROOF, *, extras=None, policy=None, **kwargs):
        with tempfile.TemporaryDirectory(prefix="CX 证明 ") as tmp:
            stage = Path(tmp)
            for name, text in {"Spec.lean": spec, "Proofs.lean": proof, **(extras or {})}.items():
                path = stage / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            result = kernel.check(stage, ROW, self.tools, policy or {}, **kwargs)
        self.assertEqual(result["status"], status, result)
        self.assertEqual(len(result["diagnostics"]), int(status != "passed"))
        return result["axioms"]

    def test_definitional_equality_and_fresh_sources(self):
        spec = "def Spec.goal : Prop := ∀ x : Nat, x + 0 = x\n"
        proof = "import Spec\ntheorem Proofs.goal : ∀ a : Nat, a = a := by intro a; rfl\n"
        self.run_case("passed", spec, proof, expected="∀ n : Nat, n + 0 = n",
                      extras={"Spec.olean": "not an olean", "lakefile.toml": "unused"})

    def test_wrong_proposition(self):
        self.run_case("failed", proof="import Spec\ntheorem Proofs.goal : 0 = 0 := rfl\n")

    def test_wrong_extracted_proposition(self):
        self.run_case("failed", expected="0 = 0")

    def test_proof_must_be_a_theorem(self):
        self.run_case("failed", proof=PROOF.replace("theorem", "def"))

    def test_closed_statement(self):
        self.run_case("failed", spec="def Spec.goal (n : Nat) : Prop := True\n",
                      proof=PROOF.replace("Spec.goal", "Spec.goal 1"))

    def test_sorry_in_dependency(self):
        names = self.run_case("blocked",
                              proof="import Spec\nimport P.Helper\ntheorem Proofs.goal : Spec.goal := P.fake\n",
                              extras={"P/Helper.lean": "theorem P.fake : True := by sorry\n"},
                              policy={"allowed_axioms": ["sorryAx"]})
        self.assertIn("sorryAx", names)

    def test_axiom_in_spec_despite_unfolded_proof_type(self):
        # The theorem has no dependency on the custom axiom on its own.
        names = self.run_case("blocked", spec="axiom secret : Nat\n"
                              "def Spec.goal : Prop := (fun _ : Nat => True) secret\n",
                              proof=PROOF.replace("Spec.goal", "True"))
        self.assertIn("secret", names)

    def test_dependency_policy(self):
        lemma = {"Lib/Facts.lean": "axiom Lib.fact : True\n"}
        proof = "import Spec\nimport Lib.Facts\ntheorem Proofs.goal : Spec.goal := Lib.fact\n"
        self.assertIn("Lib.fact", self.run_case("blocked", proof=proof, extras=lemma))
        self.assertIn("Lib.fact", self.run_case("passed", proof=proof, extras=lemma,
                                                policy={"allowed_axioms": ["Lib.fact"]}))

    def test_axiom_type_must_be_auditable(self):
        spec = ("axiom hidden : Nat\naxiom permitted : (fun _ : Nat => True) hidden\n"
                "def Spec.goal : Prop := True\n")
        proof = "import Spec\ntheorem Proofs.goal : Spec.goal := permitted\n"
        names = self.run_case("blocked", spec, proof, policy={"allowed_axioms": ["permitted"]})
        self.assertEqual(names, ["hidden", "permitted"])

    def test_plugin_and_native_shortcut(self):
        for code in ("#eval IO.println \"untrusted\"", "theorem fake : True := by native_decide",
                     "@[extern \"plugin\"] opaque f : Nat"):
            with self.subTest(code=code):
                self.run_case("blocked", proof=PROOF + code + "\n")

    def test_spec_cannot_import_candidate(self):
        self.run_case("unsupported", spec="import Foo\n" + SPEC,
                      extras={"Foo.lean": "import Proofs\n"})

    def test_timeout(self):
        self.run_case("timeout", policy={"timeout_seconds": 0.001})
        self.run_case("timeout", spec="def Spec.goal : Prop := ∀ n : Nat, n + 1 > n\n",
                      policy={"max_heartbeats": 1})


if __name__ == "__main__":
    unittest.main()
