#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S11 report/reader evidence units, never assembling or executing object input."""
from pathlib import Path
import tempfile
import unittest

import s11_native_machine_cli as gate
from s11_native_machine_elf import ELF_HEADER, SECTION, inspect_object, span, string_at


class MachineGateUnit(unittest.TestCase):
    def test_current_scope_requires_machine_and_serialized_object_evidence(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1,
                  "scope": "native-runtime-scope-v1", "fullStrict": False,
                  "cxxEdition": 26}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "functions": 2, "initializedFunctions": 2,
                   "referenceBindings": 0, "closedAliasReads": 0,
                   "typeIdentityChecks": 3, "lookupIdentityChecks": 2,
                   "conversionChecks": 0, "selectedCallChecks": 2,
                   "templateInstanceChecks": 0, "templateCallChecks": 0,
                   "templateInstanceReuses": 0, "constraintSelectionChecks": 0,
                   "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0,
                   "constantValueChecks": 0, "constantCallChecks": 0,
                   "editionFeatureChecks": 0, "sourceFunctionsChecked": 2,
                   "constantOnlyFunctions": 0, "loopProofChecks": 1,
                   "controlTransferChecks": 0, "cfgNodes": 12, "cfgEdges": 15,
                   "cfgWorkSteps": 20, "cfgEdgeWorkSteps": 15, "cfgRounds": 2,
                   "cfgScheduleNodeSteps": 15, "cfgScheduleEdgeSteps": 15,
                   "cfgBlocks": 5, "cfgInstructions": 10, "validatedLowIR": True,
                   "objectLayoutChecks": 0, "objectLifetimeChecks": 0,
                   "memberAccessChecks": 0, "objectCallChecks": 0,
                   "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0,
                   "machineFunctions": 2, "machineInstructions": 12,
                   "machineCodeBytes": 24, "machineBranchChecks": 2,
                   "machineRelocationChecks": 2, "machineSectionChecks": 4,
                   "machineSymbolChecks": 2, "machineMirInstructions": 10,
                   "machinePrunedFunctions": 0, "abiFunctions": 2, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 2, "abiSymbolChecks": 2, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 128,
                   "validatedMachine": True, "validatedObject": True,
                   "accepted": True, "errors": 0, "unsafe": 0}
        self.assertTrue(gate.machine_policy_ok(policy, summary))
        self.assertFalse(gate.machine_policy_ok({**policy, "scope": "native-object-scope-v1"}, summary))
        self.assertFalse(gate.machine_policy_ok({**policy, "cxxEdition": 29}, summary))
        for key, wrong in (("machineFunctions", 1), ("machineFunctions", 3),
                           ("machineFunctions", True), ("machineInstructions", 1),
                           ("machineCodeBytes", 11), ("machineBranchChecks", 0),
                           ("machineRelocationChecks", 1), ("machineSymbolChecks", 1),
                           ("objectBytes", 23), ("validatedMachine", False),
                           ("validatedObject", False), ("accepted", False),
                           ("unsafe", 1), ("errors", 1)):
            self.assertFalse(gate.machine_policy_ok(policy, {**summary, key: wrong}))

    def test_bounded_read_only_object_reader_rejects_nonobjects(self):
        # Synthetic inert header-only inputs in memory. These are never
        # written to disk, handed to a linker, or executed.
        ident = b"\x7fELF\x02\x01\x01" + bytes(9)
        def header(kind=1, machine=62, shoff=64, shnum=2):
            return ELF_HEADER.pack(ident, kind, machine, 1, 0, 0, shoff, 0,
                                   ELF_HEADER.size, 0, 0, SECTION.size, shnum, 1)
        for bad in (b"", b"\x7fELF", header(kind=2), header(machine=183),
                    header(shoff=999), header(shnum=65535), header()):
            with self.assertRaises(ValueError):
                inspect_object(bad, {"main"}, {"callee"})
        for offset, length in ((-1, 1), (2, 2), (5, 0), (0, -1)):
            with self.assertRaises(ValueError):
                span(b"abc", offset, length, "controlled span")
        self.assertEqual(string_at(b"abc\0", 0), "abc")
        with self.assertRaises(ValueError):
            string_at(b"abc", 0)
        with self.assertRaises(AssertionError):
            gate.object_witness(b"", "main.cpp", {"objectBytes": 64})

    def test_actual_source_bound_refusals_and_old_program_guards(self):
        self.assertEqual(gate.NEGATIVE, (
            ("unproved-arithmetic", "CX3008", 3),
            ("uninitialized-value", "CXN1003", 5),
            ("unsupported-machine-form", "CX3004", 3),
        ))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            for _, code, line in gate.NEGATIVE:
                row = f"ERROR: {source}:{line}:12 [{code}] current typed gate refusal"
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
