#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure acceptance helper tests; synthetic receipts never count as execution."""
from pathlib import Path
import tempfile
import unittest

import s04_native_safe_conversion_cli as gate


class ConversionGateUnit(unittest.TestCase):
    def test_current_scope_and_positive_measured_conversion_call_work(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 3, "initializedFunctions": 3,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 2, "lookupIdentityChecks": 2,
                   "conversionChecks": 4, "selectedCallChecks": 2, "templateInstanceChecks": 0, "templateCallChecks": 0, "templateInstanceReuses": 0, "constraintSelectionChecks": 0, "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 3, "cfgEdges": 0, "cfgWorkSteps": 3, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 3, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.conversion_policy_ok(policy, summary))
        for old in ("native-scalar-scope-v1", "native-borrow-scope-v1", "native-types-scope-v1", "native-conversion-scope-v1", "native-template-scope-v1", "native-constraint-scope-v1"):
            self.assertFalse(gate.conversion_policy_ok({**policy, "scope": old}, summary))
        for key, wrong in (("conversionChecks", 0), ("selectedCallChecks", 0),
                           ("selectedCallChecks", True), ("accepted", False),
                           ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.conversion_policy_ok(policy, {**summary, key: wrong}))

    def test_ambiguity_requires_real_source_location_and_semantic_diagnostic(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            actual = f"ERROR: {source}:6:12: ambiguous overload"
            self.assertEqual(gate.frontend_ambiguity_diagnostics(actual, source, root, 6), [actual])
            for wrong in (actual.replace(":6:", ":5:"),
                          actual.replace("ambiguous overload", "unexpected token"),
                          actual.replace(str(source), str(root / "other/a.cpp")),
                          actual.replace("ambiguous overload", "[CXN0001] ambiguous")):
                self.assertFalse(gate.frontend_ambiguity_diagnostics(wrong, source, root, 6))

    def test_frontend_ambiguity_is_not_unproved_strict_conversion(self):
        self.assertEqual(gate.NEGATIVE, (
            ("out-of-range", "CXN0001", 4),
            ("unproved-runtime", "CXN0001", 5),
            ("ambiguous", "frontend", 6),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            row = f"ERROR: {source}:4:20 [CXN0001] native scalar conversion sequence is not proved safe"
            self.assertEqual(gate.exact_diagnostics(row, source, root, "CXN0001", 4), [row])
            self.assertFalse(gate.frontend_ambiguity_diagnostics(row, source, root, 4))

    def test_stale_output_exec_is_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
