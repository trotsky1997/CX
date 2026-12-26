#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S06 evidence-gate tests; synthetic rows are not real execution."""
from pathlib import Path
import tempfile
import unittest

import s06_native_constraint_cli as gate


class ConstraintGateUnit(unittest.TestCase):
    def test_current_scope_and_actual_constraint_specialization_checks(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 3, "initializedFunctions": 3,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 3,
                   "templateInstanceChecks": 1, "templateCallChecks": 3,
                   "templateInstanceReuses": 1,
                   "constraintSelectionChecks": 2, "specializationChecks": 1, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 3, "cfgEdges": 0, "cfgWorkSteps": 3, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 3, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.constraint_policy_ok(policy, summary))
        for old in ("native-types-scope-v1", "native-conversion-scope-v1", "native-template-scope-v1", "native-constraint-scope-v1"):
            self.assertFalse(gate.constraint_policy_ok({**policy, "scope": old}, summary))
        for key, wrong in (("constraintSelectionChecks", 0), ("specializationChecks", 0),
                           ("specializationChecks", True), ("accepted", False),
                           ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.constraint_policy_ok(policy, {**summary, key: wrong}))

    def test_frontend_unsatisfied_and_ambiguous_are_distinct_and_source_bound(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            unsatisfied = f"ERROR: {source}:5:12: no viable function for the call"
            ambiguous = f"ERROR: {source}:7:12: ambiguous call to overloaded function"
            self.assertEqual(gate.frontend_constraint_diagnostics(
                unsatisfied, source, root, 5, "frontend-unsatisfied"), [unsatisfied])
            self.assertEqual(gate.frontend_constraint_diagnostics(
                ambiguous, source, root, 7, "frontend-ambiguous"), [ambiguous])
            self.assertFalse(gate.frontend_constraint_diagnostics(
                unsatisfied, source, root, 5, "frontend-ambiguous"))
            self.assertFalse(gate.frontend_constraint_diagnostics(
                ambiguous, source, root, 6, "frontend-ambiguous"))
            self.assertFalse(gate.frontend_constraint_diagnostics(
                ambiguous.replace(str(source), str(root / "other/a.cpp")),
                source, root, 7, "frontend-ambiguous"))

    def test_unsafe_selected_specialization_requires_native_strict_source_diagnostic(self):
        self.assertEqual(gate.NEGATIVE, (
            ("unsatisfied", "frontend-unsatisfied", 5),
            ("ambiguous", "frontend-ambiguous", 7),
            ("unsafe-specialization", "CXN1003", 5),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            row = f"ERROR: {source}:5:12 [CXN1003] uninitialized local"
            self.assertEqual(gate.exact_diagnostics(row, source, root, "CXN1003", 5), [row])
            self.assertFalse(gate.frontend_constraint_diagnostics(
                row, source, root, 5, "frontend-unsatisfied"))

    def test_stale_output_exec_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
