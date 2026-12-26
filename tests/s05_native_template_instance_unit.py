#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S05 receipt gate checks; synthetic rows are never actual proof."""
from pathlib import Path
import tempfile
import unittest

import s05_native_template_instance_cli as gate


class TemplateGateUnit(unittest.TestCase):
    def test_unique_instantiated_body_and_repeated_real_call_check_requirement(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "cxxEdition": 26, "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 2, "initializedFunctions": 2,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 3,
                   "templateInstanceChecks": 1, "templateCallChecks": 3, "templateInstanceReuses": 2, "constraintSelectionChecks": 0, "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 2, "cfgEdges": 0, "cfgWorkSteps": 2, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 2, "constantOnlyFunctions": 0,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.template_policy_ok(policy, summary))
        for old in ("native-scalar-scope-v1", "native-borrow-scope-v1",
                    "native-types-scope-v1", "native-conversion-scope-v1", "native-template-scope-v1", "native-constraint-scope-v1"):
            self.assertFalse(gate.template_policy_ok({**policy, "scope": old}, summary))
        for key, wrong in (("templateInstanceChecks", 0), ("templateInstanceChecks", 2),
                           ("templateCallChecks", 0), ("templateCallChecks", 2),
                           ("templateInstanceChecks", True), ("accepted", False),
                           ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.template_policy_ok(policy, {**summary, key: wrong}))

    def test_frontend_template_argument_requires_real_source_line(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            actual = f"ERROR: {source}:5:21: undeclared name"
            self.assertEqual(gate.frontend_template_diagnostics(actual, source, root, 5), [actual])
            for wrong in (actual.replace(":5:", ":4:"),
                          actual.replace("undeclared name", "unexpected token"),
                          actual.replace(str(source), str(root / "other/a.cpp")),
                          actual.replace("undeclared name", "[CXN0001] undeclared name")):
                self.assertFalse(gate.frontend_template_diagnostics(wrong, source, root, 5))

    def test_instantiated_body_failure_remains_real_safety_diagnostic(self):
        self.assertEqual(gate.NEGATIVE, (
            ("bad-type", "frontend", 5),
            ("uninitialized", "CXN1003", 5),
            ("unproved-runtime", "CX3008", 4),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            row = f"ERROR: {source}:5:12 [CXN1003] uninitialized scalar"
            self.assertEqual(gate.exact_diagnostics(row, source, root, "CXN1003", 5), [row])
            self.assertFalse(gate.frontend_template_diagnostics(row, source, root, 5))

    def test_stale_output_exec_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
