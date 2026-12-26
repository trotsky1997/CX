#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S07 evidence gate checks, not execution evidence."""
from pathlib import Path
import tempfile
import unittest

import s07_native_constant_evaluation_cli as gate


class ConstantGateUnit(unittest.TestCase):
    def test_current_scope_and_measured_constant_checks(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 3, "initializedFunctions": 3,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 3,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 2, "constantCallChecks": 2, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 3, "cfgEdges": 0, "cfgWorkSteps": 3, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 3, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.constant_policy_ok(policy, summary))
        for old in ("native-template-scope-v1", "native-constraint-scope-v1", "hosted-subset"):
            self.assertFalse(gate.constant_policy_ok({**policy, "scope": old}, summary))
        for key, wrong in (("constantValueChecks", 0), ("constantCallChecks", 0),
                           ("constantValueChecks", True), ("accepted", False),
                           ("normalizedConstraintSelectionChecks", -1), ("errors", 1),
                           ("unsafe", 1)):
            self.assertFalse(gate.constant_policy_ok(policy, {**summary, key: wrong}))

    def test_frontend_constant_rejection_must_be_source_bound(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            immediate = f"ERROR: {source}:4:12: call to consteval function is not a constant expression"
            overflow = f"ERROR: {source}:3:27: an arithmetic operation with an undefined result"
            self.assertEqual(gate.frontend_constant_diagnostics(
                immediate, source, root, 4, "frontend-immediate"), [immediate])
            self.assertEqual(gate.frontend_constant_diagnostics(
                overflow, source, root, 3, "frontend-overflow"), [overflow])
            self.assertFalse(gate.frontend_constant_diagnostics(
                overflow, source, root, 4, "frontend-overflow"))
            self.assertFalse(gate.frontend_constant_diagnostics(
                overflow.replace(":3:27:", ":3:26:"), source, root, 3, "frontend-overflow"))
            self.assertFalse(gate.frontend_constant_diagnostics(
                overflow.replace("undefined result", "unrelated result"), source, root, 3, "frontend-overflow"))
            self.assertFalse(gate.frontend_constant_diagnostics(
                overflow.replace(str(source), str(root / "other/a.cpp")),
                source, root, 3, "frontend-overflow"))

    def test_runtime_constexpr_body_is_separate_strict_failure(self):
        self.assertEqual(gate.NEGATIVE, (
            ("runtime-immediate", "frontend-immediate", 4),
            ("constant-overflow", "frontend-overflow", 3),
            ("unproved-constexpr-runtime", "CX3008", 3),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            row = f"ERROR: {source}:3:12 [CX3008] signed arithmetic range is not proved"
            self.assertEqual(gate.exact_diagnostics(row, source, root, "CX3008", 3), [row])
            self.assertFalse(gate.frontend_constant_diagnostics(
                row, source, root, 3, "frontend-overflow"))

    def test_stale_output_execution_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
