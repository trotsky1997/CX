#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure receipt gate tests; synthetic rows do not count as execution evidence."""
from pathlib import Path
import tempfile
import unittest

import s03_native_type_lookup_cli as gate


class TypeLookupGateUnit(unittest.TestCase):
    def test_requires_new_scope_and_measured_type_lookup_identity(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 2, "initializedFunctions": 2,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2, "conversionChecks": 0, "selectedCallChecks": 0, "templateInstanceChecks": 0, "templateCallChecks": 0, "templateInstanceReuses": 0, "constraintSelectionChecks": 0, "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 2, "cfgEdges": 0, "cfgWorkSteps": 2, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 2, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.typed_policy_ok(policy, summary))
        for wrong in ("native-scalar-scope-v1", "native-borrow-scope-v1", "native-types-scope-v1", "native-conversion-scope-v1", "native-template-scope-v1", "native-constraint-scope-v1", "hosted-subset"):
            self.assertFalse(gate.typed_policy_ok({**policy, "scope": wrong}, summary))
        for key, wrong in (("typeIdentityChecks", 0), ("lookupIdentityChecks", 0),
                           ("typeIdentityChecks", True), ("referenceBindings", -1),
                           ("accepted", False), ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.typed_policy_ok(policy, {**summary, key: wrong}))

    def test_frontend_lookup_requires_actual_source_line_and_semantic_message(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            actual = f"ERROR: {source}:5:17: undeclared name"
            self.assertEqual(gate.frontend_lookup_diagnostics(actual, source, root, 5), [actual])
            for wrong in (actual.replace(":5:", ":6:"),
                          actual.replace("undeclared name", "unexpected token"),
                          actual.replace(str(source), str(root / "other/a.cpp")),
                          actual.replace("undeclared name", "[CXN1003] undeclared name")):
                self.assertFalse(gate.frontend_lookup_diagnostics(wrong, source, root, 5))

    def test_native_strict_and_frontend_failures_are_distinct(self):
        self.assertEqual(gate.NEGATIVE, (
            ("missing-name", "frontend", 6),
            ("missing-type", "frontend", 5),
            ("uninitialized", "CXN1003", 6),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            msg = f"ERROR: {source}:6:12 [CXN1003] uninitialized scalar"
            self.assertEqual(gate.exact_diagnostics(msg, source, root, "CXN1003", 6), [msg])
            self.assertFalse(gate.frontend_lookup_diagnostics(msg, source, root, 6))

    def test_old_or_alternate_application_execution_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
