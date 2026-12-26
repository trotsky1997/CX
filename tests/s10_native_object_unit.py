#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S10 object evidence-gate units; synthetic receipts are not execution proof."""
from pathlib import Path
import tempfile
import unittest

import s10_native_object_cli as gate


class ObjectGateUnit(unittest.TestCase):
    def test_current_scope_object_identity_lifetime_and_member_proofs(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False,
                  "cxxEdition": 26}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 1, "initializedFunctions": 1,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 0,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 0, "constantCallChecks": 0,
                   "editionFeatureChecks": 0, "sourceFunctionsChecked": 1,
                   "constantOnlyFunctions": 0, "loopProofChecks": 0,
                   "controlTransferChecks": 0, "cfgNodes": 12, "cfgEdges": 15,
                   "cfgWorkSteps": 20, "cfgEdgeWorkSteps": 15, "cfgRounds": 2,
                   "cfgScheduleNodeSteps": 15, "cfgScheduleEdgeSteps": 15,
                   "cfgBlocks": 5, "cfgInstructions": 10, "validatedLowIR": True,
                   "objectLayoutChecks": 1, "objectLifetimeChecks": 2,
                   "memberAccessChecks": 4, "objectCallChecks": 0, "objectMemoryRegions": 4, "objectFieldReads": 4, "objectFieldWrites": 4, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.object_policy_ok(policy, summary))
        self.assertFalse(gate.object_policy_ok({**policy, "cxxEdition": 29}, summary))
        self.assertFalse(gate.object_policy_ok({**policy, "scope": "native-cfg-scope-v1"}, summary))
        for key, wrong in (("objectLayoutChecks", 0), ("objectLayoutChecks", True),
                           ("objectLifetimeChecks", 1), ("memberAccessChecks", 1),
                           ("objectCallChecks", -1), ("objectMemoryRegions", 0),
                           ("objectFieldReads", 0), ("objectFieldWrites", 0), ("cfgScheduleNodeSteps", 0),
                           ("validatedLowIR", False), ("accepted", False),
                           ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.object_policy_ok(policy, {**summary, key: wrong}))

    def test_actual_source_diagnostic_for_each_unproved_object_case(self):
        self.assertEqual(gate.NEGATIVE, (
            ("uninitialized-field", "CXN1003", 6),
            ("escaped-member", "CX2004", 5),
            ("unproved-copy", "CXN0001", 5),
            ("unproved-constructor", "CXN0001", 2),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for _, kind, line in gate.NEGATIVE:
                row = f"ERROR: {source}:{line}:12 [{kind}] scoped object proof refusal"
                self.assertEqual(gate.exact_diagnostics(row, source, root, kind, line), [row])
                self.assertFalse(gate.exact_diagnostics(row, source, root, kind, line + 1))
                self.assertFalse(gate.exact_diagnostics(
                    row.replace(str(source), str(root / "other/a.cpp")), source, root, kind, line))

    def test_stale_executable_detection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
