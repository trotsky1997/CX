#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Receipt/coverage gate unit tests. Synthetic rows are not actual proof."""
from pathlib import Path
import tempfile
import unittest

import s02_native_local_borrow_cli as gate


class BorrowGateUnit(unittest.TestCase):
    def test_requires_current_scope_and_real_closed_alias_read(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 1, "initializedFunctions": 1,
                   "referenceBindings": 1, "closedAliasReads": 1, "typeIdentityChecks": 0, "lookupIdentityChecks": 0, "conversionChecks": 0, "selectedCallChecks": 0, "templateInstanceChecks": 0, "templateCallChecks": 0, "templateInstanceReuses": 0, "constraintSelectionChecks": 0, "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 1, "cfgEdges": 0, "cfgWorkSteps": 1, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 1, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.borrowed_policy_ok(policy, summary))
        for key, wrong in (("scope", "native-scalar-scope-v1"), ("scope", "native-borrow-scope-v1"), ("scope", "native-types-scope-v1"), ("scope", "native-conversion-scope-v1"), ("scope", "native-template-scope-v1"), ("scope", "native-constraint-scope-v1"), ("backend", "gcc"),
                           ("mode", 0), ("fullStrict", True)):
            self.assertFalse(gate.borrowed_policy_ok({**policy, key: wrong}, summary))
        for key, wrong in (("referenceBindings", 0), ("closedAliasReads", 0),
                           ("accepted", False), ("errors", 1), ("unsafe", 1),
                           ("initializedFunctions", 0)):
            self.assertFalse(gate.borrowed_policy_ok(policy, {**summary, key: wrong}))

    def test_same_output_and_alternate_old_program_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            executable = root / "out" / gate.PACKAGE
            rows = [{"exe": str(executable)}, {"exe": str(root / "older" / gate.PACKAGE)},
                    {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, executable, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], executable, root), [])

    def test_negative_contracts_have_precise_separate_sites(self):
        self.assertEqual(gate.NEGATIVE, (
            ("local-escape", "CX2004", 5),
            ("alias-escape", "CX2004", 6),
            ("mutable-owner", "CX2008", 6),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            line = f"ERROR: {source}:6:12 [CX2004] dangling reference"
            self.assertEqual(gate.exact_diagnostics(line, source, root, "CX2004", 6), [line])
            self.assertFalse(gate.exact_diagnostics(line, source, root, "CX2004", 5))
            self.assertFalse(gate.exact_diagnostics(line, source, root, "CXN0001", 6))


if __name__ == "__main__":
    unittest.main()
