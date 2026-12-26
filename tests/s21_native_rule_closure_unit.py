#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S21 policy and failure shape guards; no fabricated accepted execution."""
from pathlib import Path
import tempfile
import unittest

from s01_native_first_dogfood_cli import language_rules_ok, RULE_COUNTERS
from s21_native_rule_closure_cli import actual_rule_rejection, NEGATIVE
from s21_native_rule_closure_trace import closure_trace


class RuleGate(unittest.TestCase):
    def test_current_rule_scope_and_required_work(self):
        policy = {"rulesScope": "native-language-rules-v1"}
        work = {**dict.fromkeys(RULE_COUNTERS, 0), "functions": 1, "integerRuleWorkSteps": 1,
                "integerRuleFunctions": 1, "integerRuleChecks": 1, "integerRuleProved": 1,
                "exclusiveLoanChecks": 1, "mutableAliasWrites": 1}
        self.assertTrue(language_rules_ok(policy, work))
        for key in RULE_COUNTERS:
            changed = work.copy()
            del changed[key]
            self.assertFalse(language_rules_ok(policy, changed))
        for key, bad in (("integerRuleProved", 0), ("integerRuleFunctions", 2),
                         ("integerRuleWorkSteps", 0), ("exclusiveLoanChecks", 0), ("sharedLoanChecks", -1)):
            self.assertFalse(language_rules_ok(policy, {**work, key: bad}))
        self.assertFalse(language_rules_ok({"rulesScope": "legacy"}, work))

    def test_no_integer_candidate_has_genuine_zero_work(self):
        policy = {"rulesScope": "native-language-rules-v1"}
        work = {**dict.fromkeys(RULE_COUNTERS, 0), "functions": 1}
        self.assertTrue(language_rules_ok(policy, work))
        for key in ("integerRuleChecks", "integerRuleProved", "integerRuleWorkSteps", "integerRuleStateCells"):
            self.assertFalse(language_rules_ok(policy, {**work, key: 1}))
        self.assertFalse(language_rules_ok(policy, {**work, "integerRuleFunctions": 1}))

    def test_exact_rejection_source_code_and_native_proof(self):
        src = Path("/workspace/user/main.cpp")
        row = {"code": "CX2008", "line": 5, "column": 5, "message": "mutation while a borrow is live"}
        display = {**row, "source": str(src), "severity": "error"}
        original = {**row, "file": str(src)}
        evidence = {"policy": {"rulesScope": "native-language-rules-v1"},
                    "summary": {**dict.fromkeys(RULE_COUNTERS, 0), "accepted": False, "errors": 1},
                    "diagnostics": [original]}
        report = {"diagnostics": [display], "safety": {"nativeSafety": evidence}}
        self.assertEqual(actual_rule_rejection(report, src, "CX2008", 5), [display])
        with self.assertRaises(AssertionError):
            actual_rule_rejection(report, src, "CX2001", 5)
        with self.assertRaises(AssertionError):
            actual_rule_rejection(report, src, "CX2008", 6)
        self.assertEqual(len({code for _, code, _ in NEGATIVE}), len(NEGATIVE))

    def test_actual_strict_compile_trace_without_accidental_link(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sdk = root / "sdk"
            driver = sdk / "bin/cxc"
            args = [str(driver), "--backend=native", "--strict", "-std=c++26", "-nostdinc", "-nostdinc++",
                    f"--sysroot={sdk / 'sysroot'}", f"--safety-report={root / 'safety.jsonl'}",
                    "-c", str(root / "main.cpp"), "-o", str(root / "main.o")]
            def check(argv):
                return closure_trace([{"exe": str(driver), "argv": argv}], driver, root, sdk, False, False)
            self.assertEqual(check(args)["object"], root / "main.o")
            for invalid in (args + ["--linker=cxclinker"], args + ["--strict-program"],
                            [a for a in args if a != "--strict"], args + [str(root / "other.cpp")]):
                with self.assertRaises(AssertionError):
                    check(invalid)


if __name__ == "__main__":
    unittest.main()
