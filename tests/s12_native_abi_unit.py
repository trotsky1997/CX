#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure ABI evidence guard checks; no object is assembled, linked or executed."""
from pathlib import Path
import tempfile
import unittest

import s12_native_abi_cli as gate
from s12_native_abi_elf import inspect_external_pair
from s11_native_machine_elf import ELF_HEADER, SECTION


class ABIGateUnit(unittest.TestCase):
    def test_current_abi_scope_and_actual_counter_consistency(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False,
                  "cxxEdition": 26}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 3, "initializedFunctions": 3,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 4,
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
                   "machineRelocationChecks": 4, "machineSectionChecks": 4,
                   "machineSymbolChecks": 3, "machineMirInstructions": 10,
                   "machinePrunedFunctions": 0, "objectBytes": 128,
                   "validatedMachine": True, "validatedObject": True,
                   "abiFunctions": 3, "abiCalls": 4, "abiParameterChecks": 30,
                   "abiRegisterArguments": 24, "abiStackArguments": 6,
                   "abiStackArgumentBytes": 48, "abiReturnChecks": 7,
                   "abiSymbolChecks": 3, "abiMangledSymbols": 2,
                   "abiCLinkageSymbols": 1, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.abi_policy_ok(policy, summary))
        self.assertFalse(gate.abi_policy_ok({**policy, "scope": "native-machine-scope-v1"}, summary))
        self.assertFalse(gate.abi_policy_ok({**policy, "cxxEdition": 29}, summary))
        for key, wrong in (("abiFunctions", 2), ("abiCalls", 3),
                           ("abiParameterChecks", 29), ("abiStackArguments", 5),
                           ("abiStackArgumentBytes", 40), ("abiRegisterArguments", 17),
                           ("abiReturnChecks", 2), ("abiSymbolChecks", 4),
                           ("abiMangledSymbols", 0), ("abiCLinkageSymbols", 2),
                           ("validatedABI", False), ("validatedObject", False),
                           ("objectBytes", 23), ("unsafe", 1), ("errors", 1)):
            self.assertFalse(gate.abi_policy_ok(policy, {**summary, key: wrong}))

    def test_cross_tu_observer_requires_real_bounded_relocatable_objects(self):
        # Inert header-only negative input is never emitted, linked or run.
        ident = b"\x7fELF\x02\x01\x01" + bytes(9)
        truncated = ELF_HEADER.pack(ident, 1, 62, 1, 0, 0, 64, 0,
                                    ELF_HEADER.size, 0, 0, SECTION.size, 2, 1)
        for consumer, provider in ((b"", b""), (truncated, b""), (b"", truncated)):
            with self.assertRaises(ValueError):
                inspect_external_pair(consumer, provider, "_Z10abi_bridgeiiiiiiii")
        with self.assertRaises(AssertionError):
            gate.object_witness(b"", "main.cpp", {"objectBytes": 64})

    def test_real_source_refusals_and_stale_execution_guards(self):
        self.assertEqual(gate.NEGATIVE, (
            ("unproved-external", "CXN0001", 4),
            ("unproved-variadic", "CXN0001", 2),
            ("unproved-pointer-signature", "CXN0001", 2),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for _, code, line in gate.NEGATIVE:
                row = f"ERROR: {source}:{line}:12 [{code}] current typed ABI refusal"
                self.assertEqual(gate.exact_diagnostics(row, source, root, code, line), [row])
                self.assertFalse(gate.exact_diagnostics(row, source, root, code, line + 1))
                self.assertFalse(gate.exact_diagnostics(
                    row.replace(str(source), str(root / "other/a.cpp")), source, root, code, line))
            exe = root / "out" / gate.PACKAGE
            rows = [{"exe": str(exe)}, {"exe": str(root / "old" / gate.PACKAGE)}, {"exe": "/sdk/cxc"}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])


if __name__ == "__main__":
    unittest.main()
