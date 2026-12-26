#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S08 evidence-gate checks; synthetic records are not execution evidence."""
from pathlib import Path
import tempfile
import unittest

import s08_native_language_editions_cli as gate


class LanguageEditionGateUnit(unittest.TestCase):
    def test_current_policy_requires_actual_edition_proof_and_coverage(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 2, "initializedFunctions": 2,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 0,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 0, "constantCallChecks": 0,
                   "editionFeatureChecks": 3, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 2, "cfgEdges": 0, "cfgWorkSteps": 2, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 2,
                   "constantOnlyFunctions": 0, "accepted": True, "errors": 0, "unsafe": 0}
        for edition in (23, 26, 29):
            actual = {**policy, "cxxEdition": edition}
            self.assertTrue(gate.edition_policy_ok(actual, summary, edition))
            self.assertFalse(gate.edition_policy_ok(actual, summary, edition + 1))
        actual = {**policy, "cxxEdition": 26}
        self.assertFalse(gate.edition_policy_ok({**actual, "scope": "native-constant-scope-v1"}, summary, 26))
        self.assertFalse(gate.edition_policy_ok(policy, summary, 26))
        self.assertFalse(gate.edition_policy_ok({**actual, "cxxEdition": "26"}, summary, 26))
        for key, wrong in (("editionFeatureChecks", 0), ("editionFeatureChecks", True),
                           ("sourceFunctionsChecked", 1), ("constantOnlyFunctions", 1),
                           ("accepted", False), ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.edition_policy_ok(actual, {**summary, key: wrong}, 26))

    def test_observed_compile_argv_must_select_the_actual_edition(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            cxc = root / "cxc"
            common = ["cxc", "--backend=native", "--strict", "-nostdinc",
                      "-nostdinc++", "--safety-report=a.jsonl", "-c", "a.cpp", "-o", "a.o"]
            for edition in (23, 26, 29):
                row = {"exe": str(cxc), "argv": common + [f"-std=c++{edition}"]}
                self.assertEqual(set(gate.edition_steps([row], cxc, root, edition)[0]), {"a.cpp"})
                with self.assertRaises(AssertionError):
                    gate.edition_steps([row], cxc, root, edition + 1)
            with self.assertRaises(AssertionError):
                gate.edition_steps([{"exe": str(cxc), "argv": common}], cxc, root, 26)
            with self.assertRaises(AssertionError):
                gate.edition_steps([{"exe": str(cxc), "argv": common + ["-std=c++26", "-std=c++23"]}], cxc, root, 26)

    def test_frontend_rejections_are_source_line_and_meaning_bound(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for kind, line, text in (
                ("frontend-edition", 2, "a deleted function reason requires C++26"),
                ("frontend-deleted", 5, "use of a deleted function: choose signed input"),
                ("frontend-alias-scope", 4, "undeclared function name"),
            ):
                row = f"ERROR: {source}:{line}:12: {text}"
                self.assertEqual(gate.frontend_feature_diagnostics(row, source, root, line, kind), [row])
                self.assertFalse(gate.frontend_feature_diagnostics(row, source, root, line + 1, kind))
                self.assertFalse(gate.frontend_feature_diagnostics(
                    row.replace(str(source), str(root / "other/a.cpp")), source, root, line, kind))
                self.assertFalse(gate.frontend_feature_diagnostics(
                    row.replace(text, "unrelated frontend error"), source, root, line, kind))
            alias_error = f"ERROR: {source}:4:12: undeclared function name"
            for wrong in (alias_error.replace(":4:12:", ":4:11:"),
                          alias_error.replace("undeclared function name", "undeclared name")):
                self.assertFalse(gate.frontend_feature_diagnostics(
                    wrong, source, root, 4, "frontend-alias-scope"))
            strict = f"ERROR: {source}:4:17 [CXN1003] uninitialized local"
            self.assertEqual(gate.exact_diagnostics(strict, source, root, "CXN1003", 4), [strict])
            self.assertFalse(gate.frontend_feature_diagnostics(strict, source, root, 4, "frontend-alias-scope"))

    def test_stale_executable_detection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
