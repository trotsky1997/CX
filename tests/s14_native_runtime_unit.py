#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure runtime evidence guards, never execute an invalid input."""
from pathlib import Path
import tempfile
import unittest

import s14_native_runtime_cli as gate
from s14_native_runtime_ordinary import tls_template
from s11_native_machine_elf import ELF_HEADER
from s13_native_linker_observe import PROGRAM_HEADER


class RuntimeGateUnit(unittest.TestCase):
    def test_current_runtime_scope_and_actual_noexcept_checks(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False,
                  "cxxEdition": 26}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 1, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 3, "initializedFunctions": 3,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 2,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 0, "constantCallChecks": 0,
                   "editionFeatureChecks": 0, "sourceFunctionsChecked": 3,
                   "constantOnlyFunctions": 0, "loopProofChecks": 0,
                   "controlTransferChecks": 0, "cfgNodes": 12, "cfgEdges": 15,
                   "cfgWorkSteps": 20, "cfgEdgeWorkSteps": 15, "cfgRounds": 2,
                   "cfgScheduleNodeSteps": 15, "cfgScheduleEdgeSteps": 15,
                   "cfgBlocks": 5, "cfgInstructions": 10, "validatedLowIR": True,
                   "objectLayoutChecks": 0, "objectLifetimeChecks": 0,
                   "memberAccessChecks": 0, "objectCallChecks": 0,
                   "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0,
                   "machineFunctions": 3, "machineInstructions": 12,
                   "machineCodeBytes": 24, "machineBranchChecks": 2,
                   "machineRelocationChecks": 2, "machineSectionChecks": 4,
                   "machineSymbolChecks": 3, "machineMirInstructions": 10,
                   "machinePrunedFunctions": 0, "objectBytes": 128,
                   "validatedMachine": True, "validatedObject": True,
                   "abiFunctions": 3, "abiCalls": 2, "abiParameterChecks": 4,
                   "abiRegisterArguments": 4, "abiStackArguments": 0,
                   "abiStackArgumentBytes": 0, "abiReturnChecks": 5,
                   "abiSymbolChecks": 3, "abiMangledSymbols": 2,
                   "abiCLinkageSymbols": 1, "validatedABI": True,
                   "runtimeFunctionChecks": 3, "runtimeCallChecks": 2,
                   "noexceptFunctionChecks": 1, "noexceptExpressionChecks": 2,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.runtime_policy_ok(policy, summary))
        self.assertFalse(gate.runtime_policy_ok({**policy, "scope": "native-abi-scope-v1"}, summary))
        for key, wrong in (("runtimeFunctionChecks", 0), ("runtimeCallChecks", 1),
                           ("noexceptFunctionChecks", 0), ("noexceptExpressionChecks", 1),
                           ("noexceptExpressionChecks", True), ("validatedABI", False),
                           ("accepted", False), ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.runtime_policy_ok(policy, {**summary, key: wrong}))

    def test_inert_header_only_inputs_are_not_tls_evidence(self):
        # No executable is built from these in-memory invalid placeholders.
        ident = b"\x7fELF\x02\x01\x01" + bytes(9)
        truncated = ELF_HEADER.pack(ident, 2, 62, 1, 4198400, 64, 0, 0,
                                    ELF_HEADER.size, PROGRAM_HEADER.size, 1, 0, 0, 0)
        for data in (b"", b"\x7fELF", truncated):
            with self.assertRaises(ValueError):
                tls_template(data)

    def test_source_bound_runtime_refusal_and_exact_target_report(self):
        self.assertEqual(gate.NEGATIVE, (
            ("unproved-throw", "CXN0001", 3),
            ("unproved-thread-local", "CXN0001", 3),
            ("unproved-rtti", "CXN0001", 2),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for _, code, line in gate.NEGATIVE:
                row = f"ERROR: {source}:{line}:12 [{code}] current runtime scope refusal"
                self.assertEqual(gate.exact_diagnostics(row, source, root, code, line), [row])
                self.assertFalse(gate.exact_diagnostics(row, source, root, code, line + 1))
                self.assertFalse(gate.exact_diagnostics(
                    row.replace(str(source), str(root / "other/a.cpp")), source, root, code, line))
        receipt = {"schema": "cxc.native-link-facts.v1"}
        detail = {"status": "linked", "inputs": 2, "externalInputs": 0, "nativeLink": receipt}
        self.assertIs(gate.default_link_detail({"linkDetails": {gate.PACKAGE: detail}}), receipt)
        with self.assertRaises(AssertionError):
            gate.default_link_detail({"linkDetails": {"wrong": detail}})


if __name__ == "__main__":
    unittest.main()
