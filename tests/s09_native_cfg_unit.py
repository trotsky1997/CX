#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S09 CFG evidence gate tests; synthetic receipts are not actual execution."""
from pathlib import Path
import tempfile
import unittest

import s09_native_cfg_cli as gate


class CFGGateUnit(unittest.TestCase):
    def test_current_policy_requires_actual_cfg_and_target_proofs(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False,
                  "cxxEdition": 29}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 1, "initializedFunctions": 1,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 0,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 0, "constantCallChecks": 0,
                   "editionFeatureChecks": 0, "sourceFunctionsChecked": 1,
                   "constantOnlyFunctions": 0, "loopProofChecks": 2,
                   "controlTransferChecks": 2, "cfgNodes": 12, "cfgEdges": 15,
                   "cfgWorkSteps": 20, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.cfg_policy_ok(policy, summary))
        self.assertFalse(gate.cfg_policy_ok({**policy, "cxxEdition": 26}, summary))
        self.assertFalse(gate.cfg_policy_ok({**policy, "scope": "native-language-edition-scope-v1"}, summary))
        for key, wrong in (("loopProofChecks", 1), ("controlTransferChecks", 1),
                           ("loopProofChecks", True), ("cfgNodes", 0),
                           ("cfgEdges", 0), ("cfgWorkSteps", 0),
                           ("cfgWorkSteps", True), ("cfgWorkSteps", 11), ("cfgEdgeWorkSteps", 0),
                           ("cfgBlocks", 0), ("cfgInstructions", 0), ("cfgRounds", 0), ("validatedLowIR", False), ("sourceFunctionsChecked", 0),
                           ("accepted", False), ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.cfg_policy_ok(policy, {**summary, key: wrong}))

    def test_source_bound_frontend_control_rejection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            row = f"ERROR: {source}:4:9: jump label does not name an enclosing statement"
            self.assertEqual(gate.frontend_control_diagnostics(row, source, root, 4), [row])
            self.assertFalse(gate.frontend_control_diagnostics(row, source, root, 3))
            self.assertFalse(gate.frontend_control_diagnostics(
                row.replace(str(source), str(root / "other/a.cpp")), source, root, 4))
            self.assertFalse(gate.frontend_control_diagnostics(
                row.replace("jump label does not name an enclosing statement", "unrelated frontend error"),
                source, root, 4))

    def test_uninitialized_merge_and_unknown_loop_remain_strict_failures(self):
        self.assertEqual(gate.NEGATIVE, (
            ("uninitialized-merge", "CXN1003", 5),
            ("uninitialized-loop", "CXN1003", 7),
            ("unproved-loop", "CXN0001", 4),
            ("invalid-control", "frontend-control", 4),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for kind, line in (("CXN1003", 5), ("CXN1003", 7), ("CXN0001", 4)):
                row = f"ERROR: {source}:{line}:12 [{kind}] real scoped proof refusal"
                self.assertEqual(gate.exact_diagnostics(row, source, root, kind, line), [row])
                self.assertFalse(gate.frontend_control_diagnostics(row, source, root, line))
                self.assertFalse(gate.exact_diagnostics(row, source, root, kind, line + 1))

    def test_stale_executable_detection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
