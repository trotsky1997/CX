#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure linker proof/reader transaction guards; never generate or execute an invalid image."""
from pathlib import Path
import tempfile
import unittest

from s11_native_machine_elf import ELF_HEADER
from s13_native_linker_observe import (
    PROGRAM_HEADER, accepted_link_facts, archive_members, executable_observation, link_proof,
)
from s13_native_linker_ordinary import NEGATIVE_DIAGNOSTICS, require_preserved
from s13_native_linker_cli import PACKAGE, default_link_detail


class LinkGateUnit(unittest.TestCase):
    def test_actual_link_facts_acceptance_shape_constraints(self):
        proof = {"scope": "native-link-scope-v1", "target": "linux-x86_64",
                 "linker": "cxclinker", "accepted": True, "validatedInputs": True,
                 "validatedImage": True, "objects": 3, "archiveInputs": 1,
                 "archiveMembersDecoded": 2, "archiveMembersSelected": 2,
                 "inputSectionsChecked": 15, "inputSymbolsChecked": 10,
                 "inputRelocationsChecked": 3, "sections": 4, "symbols": 8,
                 "relocations": 3, "entryAddress": 4198400, "textBytes": 64,
                 "rodataBytes": 0, "dataBytes": 4, "bssBytes": 0,
                 "executableBytes": 4096,
                 "runtimeScope": "native-runtime-scope-v1",
                 "runtimeMemberRequests": 2, "runtimeMemberHits": 1, "runtimeMembersBuilt": 1,
                 "runtimeCoreObjects": 1, "runtimeSupportObjects": 1, "runtimeEhMembers": 0,
                 "runtimeRttiMembers": 0, "runtimeTlsFileBytes": 0, "runtimeTlsMemoryBytes": 0,
                 "runtimeTlsBlockBytes": 0, "runtimeTlsRelocations": 0, "runtimeTlsStartup": False}
        facts = {"schema": "cxc.native-link-facts.v1", "requested": "cpu", "proof": proof}
        self.assertEqual(link_proof(facts, 1, 2), proof)
        for key, bad in (("accepted", False), ("validatedImage", False), ("validatedInputs", False),
                         ("target", "other"), ("linker", "ld"), ("archiveMembersDecoded", 1),
                         ("archiveMembersSelected", 3), ("archiveInputs", True),
                         ("objects", 0), ("symbols", 0), ("entryAddress", 0),
                         ("executableBytes", 0), ("runtimeScope", "old"),
                         ("runtimeMemberHits", 3), ("runtimeMembersBuilt", 0),
                         ("runtimeCoreObjects", 3), ("runtimeEhMembers", True),
                         ("runtimeTlsFileBytes", 1), ("runtimeTlsRelocations", 1),
                         ("runtimeTlsStartup", True)):
            with self.assertRaises(AssertionError):
                link_proof({**facts, "proof": {**proof, key: bad}}, 1, 2)
        with self.assertRaises(AssertionError):
            link_proof({**facts, "schema": "missing"}, 1, 2)
        with self.assertRaises(AssertionError):
            link_proof({**facts, "requested": "gpu"}, 1, 2)
        with self.assertRaises(ValueError):
            accepted_link_facts(facts, b"", 1, 2)

    def test_exact_target_keyed_native_link_detail(self):
        receipt = {"schema": "cxc.native-link-facts.v1"}
        detail = {"status": "linked", "inputs": 2, "externalInputs": 0, "nativeLink": receipt}
        self.assertIs(default_link_detail({"linkDetails": {PACKAGE: detail}}), receipt)
        for bad in ([detail], {"other": detail}, {PACKAGE: {**detail, "inputs": 1}},
                    {PACKAGE: {**detail, "externalInputs": 1}}, {PACKAGE: {**detail, "status": "failed"}}):
            with self.assertRaises(AssertionError):
                default_link_detail({"linkDetails": bad})

    def test_inert_malformed_header_data_never_becomes_executable_or_archive(self):
        ident = b"\x7fELF\x02\x01\x01" + bytes(9)
        # Header bytes only in memory: no fabricated load bytes or output file.
        def header(kind=2, machine=62, phoff=64, phnum=1):
            return ELF_HEADER.pack(ident, kind, machine, 1, 4198400, phoff, 0, 0,
                                   ELF_HEADER.size, PROGRAM_HEADER.size, phnum, 0, 0, 0)
        for data in (b"", b"\x7fELF", header(kind=1), header(machine=183),
                     header(phoff=500), header(phnum=0), header()):
            with self.assertRaises(ValueError):
                executable_observation(data)
        for data in (b"", b"!<arch>\n", b"!<arch>\nshort", b"ordinary text, not an archive"):
            with self.assertRaises(ValueError):
                archive_members(data)

    def test_exact_negative_diagnostic_meanings(self):
        unresolved = "ERROR: undefined symbol: archive_payload (referenced from /tmp/fixture/libwitness.a(bridge.o))\n"
        self.assertTrue(NEGATIVE_DIAGNOSTICS["unresolved"].search(unresolved))
        self.assertFalse(NEGATIVE_DIAGNOSTICS["unresolved"].search(
            unresolved.replace("bridge.o", "unused.o")))
        self.assertFalse(NEGATIVE_DIAGNOSTICS["unresolved"].search(
            unresolved.replace("libwitness.a", "other.a")))
        self.assertFalse(NEGATIVE_DIAGNOSTICS["unresolved"].search("ERROR: undefined symbol: unexpected\n"))
        self.assertTrue(NEGATIVE_DIAGNOSTICS["duplicate"].search("ERROR: duplicate symbol: main (defined in both inputs)\n"))
        self.assertFalse(NEGATIVE_DIAGNOSTICS["duplicate"].search("ERROR: duplicate symbol: different\n"))
        self.assertTrue(NEGATIVE_DIAGNOSTICS["wrong-format"].search("ERROR: wrong-kind.o: not an ELF object\n"))
        self.assertFalse(NEGATIVE_DIAGNOSTICS["wrong-format"].search("ERROR: unrelated error\n"))

    def test_failed_replacement_requires_both_prior_files_unchanged(self):
        with tempfile.TemporaryDirectory() as tmp:
            # Inert file placeholders only, never run.
            image = Path(tmp) / "prior-image.receipt"
            report = Path(tmp) / "prior-proof.receipt"
            image.write_bytes(b"old image")
            report.write_bytes(b"old proof")
            require_preserved(image, report, b"old image", b"old proof")
            report.write_bytes(b"changed")
            with self.assertRaises(AssertionError):
                require_preserved(image, report, b"old image", b"old proof")
            report.write_bytes(b"old proof")
            image.write_bytes(b"changed")
            with self.assertRaises(AssertionError):
                require_preserved(image, report, b"old image", b"old proof")


if __name__ == "__main__":
    unittest.main()
