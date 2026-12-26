#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure runner unit checks. Synthetic rows here never count as execution evidence."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location(
    "s01dogfood", Path(__file__).with_name("s01_native_first_dogfood_cli.py"))
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)


class ReceiptUnit(unittest.TestCase):
    def test_parse_success_and_resumed(self):
        trace = '''123 execve("/bin/cx", ["cx", "run", "--offline"], 0x0) = 0
124 execve("/usr/bin/cc1plus", ["cc1plus"], 0x0) = -1 ENOENT (No such file or directory)
125 execve("/sdk/cxc", ["cxc", "--backend=native", "-c", "a.cpp"], 0x0 <unfinished ...>
126 +++ exited with 0 +++
125 <... execve resumed>) = 0
'''
        rows = gate.exec_receipts(trace)
        self.assertEqual([r["exe"] for r in rows], ["/bin/cx", "/sdk/cxc"])
        self.assertIn("--backend=native", rows[1]["argv"])

    def test_policy_rejects_false_success(self):
        policy = {"kind": "policy", "schema": "cxc.native.safety.v1", "rulesScope": "native-language-rules-v1",
                  "backend": "native", "frontend": "CXCfronted", "mode": 1, "scope": "native-runtime-scope-v1", "cxxEdition": 26,
                  "fullStrict": False}
        summary = {"kind": "summary", "integerRuleFunctions": 0, "integerRuleChecks": 0, "integerRuleProved": 0,
                   "integerRuleWorkSteps": 0, "integerRuleStateCells": 0, "sharedLoanChecks": 0,
                   "exclusiveLoanChecks": 0, "lexicalLoanEnds": 0, "mutableAliasWrites": 0, "accepted": True, "functions": 2,
                   "initializedFunctions": 2, "referenceBindings": 0, "closedAliasReads": 0, "typeIdentityChecks": 0, "lookupIdentityChecks": 0, "conversionChecks": 0, "selectedCallChecks": 0, "templateInstanceChecks": 0, "templateCallChecks": 0, "templateInstanceReuses": 0, "constraintSelectionChecks": 0, "specializationChecks": 0, "normalizedConstraintSelectionChecks": 0, "constantValueChecks": 0, "constantCallChecks": 0, "editionFeatureChecks": 0, "loopProofChecks": 0, "controlTransferChecks": 0, "cfgNodes": 2, "cfgEdges": 0, "cfgWorkSteps": 2, "cfgEdgeWorkSteps": 1, "cfgScheduleNodeSteps": 1, "cfgScheduleEdgeSteps": 0, "objectLayoutChecks": 0, "objectLifetimeChecks": 0, "memberAccessChecks": 0, "objectCallChecks": 0, "objectMemoryRegions": 0, "objectFieldReads": 0, "objectFieldWrites": 0, "machineFunctions": 1, "machineInstructions": 1, "machineCodeBytes": 1, "machineBranchChecks": 0, "machineRelocationChecks": 0, "machineSectionChecks": 1, "machineSymbolChecks": 1, "machineMirInstructions": 1, "machinePrunedFunctions": 0, "abiFunctions": 1, "abiCalls": 0, "abiParameterChecks": 0, "abiRegisterArguments": 0, "abiStackArguments": 0, "abiStackArgumentBytes": 0, "abiReturnChecks": 1, "abiSymbolChecks": 1, "abiMangledSymbols": 0, "abiCLinkageSymbols": 0, "runtimeFunctionChecks": 0, "runtimeCallChecks": 0, "noexceptFunctionChecks": 0, "noexceptExpressionChecks": 0, "validatedABI": True, "objectBytes": 1, "validatedMachine": True, "validatedObject": True, "cfgRounds": 1, "cfgBlocks": 1, "cfgInstructions": 1, "validatedLowIR": True, "sourceFunctionsChecked": 2, "constantOnlyFunctions": 0,
                   "errors": 0, "unsafe": 0}
        self.assertTrue(gate.policy_ok(policy, summary))
        for key, wrong in (("backend", "gcc"), ("scope", "hosted-subset"), ("scope", "native-scalar-scope-v1"), ("scope", "native-borrow-scope-v1"), ("scope", "native-types-scope-v1"), ("scope", "native-conversion-scope-v1"), ("scope", "native-template-scope-v1"), ("scope", "native-constraint-scope-v1"),
                           ("mode", 0), ("fullStrict", True)):
            self.assertFalse(gate.policy_ok({**policy, key: wrong}, summary))
        for key, wrong in (("accepted", False), ("functions", 0), ("errors", 1), ("unsafe", 1)):
            self.assertFalse(gate.policy_ok(policy, {**summary, key: wrong}))

    def test_compiler_requires_explicit_native_strict(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            cxc = root / "cxc"
            core = ["cxc", "--backend=native", "--strict", "-nostdinc", "-nostdinc++",
                    "--safety-report=a.jsonl", "-c", "a.cpp", "-o", "a.o"]
            record = {"exe": str(cxc), "argv": core}
            steps, links = gate.compiler_steps([record], cxc, root)
            self.assertEqual(set(steps), {"a.cpp"})
            self.assertEqual(steps["a.cpp"]["object"], root / "a.o")
            self.assertEqual(steps["a.cpp"]["requested_report"], root / "a.jsonl")
            self.assertEqual(steps["a.cpp"]["sidecar"], root / "a.o.native-safety.jsonl")
            self.assertEqual(links, [])
            for flag in ("--backend=native", "--strict", "-nostdinc++"):
                with self.assertRaises(AssertionError):
                    gate.compiler_steps([{"exe": str(cxc), "argv": [x for x in core if x != flag]}],
                                        cxc, root)
            with self.assertRaises(AssertionError):
                gate.compiler_steps([{"exe": "/usr/bin/g++", "argv": ["g++", "a.cpp"]}], cxc, root)

    def test_old_or_alternate_program_exec_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            exe = root / "build" / gate.PACKAGE
            rows = [{"exe": str(root / "other" / gate.PACKAGE), "argv": []},
                    {"exe": str(exe), "argv": []},
                    {"exe": "/sdk/cxc", "argv": []}]
            self.assertEqual(len(gate.program_executions(rows, exe, root)), 2)
            self.assertEqual(gate.program_executions(rows[-1:], exe, root), [])

    def test_diagnostic_must_match_actual_source_and_line(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            source = root / "a.cpp"
            good = f"ERROR: {source}:5:12 [CXN1003] uninitialized scalar"
            wrong = f"ERROR: {root}/other/a.cpp:5:12 [CXN1003] uninitialized scalar"
            self.assertEqual(gate.exact_diagnostics(good, source, root, "CXN1003", 5), [good])
            self.assertFalse(gate.exact_diagnostics(wrong, source, root, "CXN1003", 5))
            self.assertFalse(gate.exact_diagnostics(good, source, root, "CXN1003", 4))

    def test_link_requires_both_real_object_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            compiles = {"a.cpp": {"object": root / "a.o"}, "main.cpp": {"object": root / "main.o"}}
            gate.same_link_objects({"argv": ["cxc", "a.o", "main.o"]}, compiles, root)
            with self.assertRaises(AssertionError):
                gate.same_link_objects({"argv": ["cxc", "a.o"]}, compiles, root)


if __name__ == "__main__":
    unittest.main()
