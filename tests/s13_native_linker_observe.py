#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only observations of actual admitted Native archives and ELF images."""
from struct import Struct

from s11_native_machine_elf import ELF_HEADER, REL, RELA, read_tables, defined_function, require, span
from s12_native_abi_elf import inspect_external_pair

PROGRAM_HEADER = Struct("<IIQQQQQQ")


def executable_observation(data):
    ident, kind, machine, version, entry, phoff, _, _, ehsize, phentsize, phnum, _, _, _ = \
        ELF_HEADER.unpack(span(data, 0, ELF_HEADER.size, "executable ELF header"))
    require(ident[:7] == b"\x7fELF\x02\x01\x01" and kind == 2 and machine == 62 and version == 1,
            "expected little-endian x86-64 ET_EXEC, not arbitrary input")
    require(ehsize == ELF_HEADER.size and phentsize == PROGRAM_HEADER.size and phnum > 0 and entry > 0,
            "invalid executable header dimensions or entry")
    rows = span(data, phoff, phnum * phentsize, "program headers")
    loads = []
    for ptype, flags, offset, vaddr, _, filesz, memsz, align in PROGRAM_HEADER.iter_unpack(rows):
        if ptype != 1:  # PT_LOAD
            continue
        require(filesz <= memsz, "load segment file range exceeds memory size")
        span(data, offset, filesz, "loadable file bytes")
        require(vaddr + memsz <= 1 << 64, "loadable address range overflow")
        loads.append({"flags": flags, "fileOffset": offset, "virtualAddress": vaddr,
                      "fileBytes": filesz, "memoryBytes": memsz, "alignment": align})
    entry_load = [s for s in loads if s["flags"] & 1 and
                  s["virtualAddress"] <= entry < s["virtualAddress"] + s["fileBytes"]]
    require(bool(entry_load), "entry is not inside executable file-backed load bytes")
    return {"objectKind": "ET_EXEC", "machine": "EM_X86_64", "imageBytes": len(data),
            "entryAddress": entry, "loadSegments": loads, "executableLoadContainsEntry": True}


def archive_members(data):
    """Only normal ar archives with the short names used by this fixture."""
    require(data.startswith(b"!<arch>\n"), "expected actual normal ar archive")
    at = 8
    members = {}
    has_index = False
    while at < len(data):
        head = span(data, at, 60, "archive member header")
        require(head[58:60] == b"`\n", "malformed archive member header")
        name = head[:16].decode("ascii").rstrip()
        raw_size = head[48:58].decode("ascii").strip()
        require(raw_size.isdecimal(), "malformed archive member size")
        size = int(raw_size)
        payload = span(data, at + 60, size, "archive member")
        if name in ("/", "/SYM64/"):
            has_index = True
        else:
            require(name.endswith("/") and name not in ("//",) and
                    not name.startswith("/") and name[:-1] not in members,
                    "unsupported or duplicate fixture archive member name")
            members[name[:-1]] = payload
        at += 60 + size
        if at & 1:
            span(data, at, 1, "archive member padding")
            at += 1
    require(at == len(data) and has_index and bool(members), "missing archive index or members")
    return members


def exact_global(symbols, name, defined):
    found = [s for rows in symbols.values() for s in rows
             if s["name"] == name and s["binding"] == 1 and bool(s["section"]) == defined]
    require(len(found) == 1, "missing exact global symbol identity: " + name)
    return found[0]


def archive_observation(archive, objects):
    members = archive_members(archive)
    require(list(members) == ["payload.o", "bridge.o", "unused.o"],
            "archive is not the actual reverse-order dependency fixture")
    for name, data in members.items():
        require(data == objects[name], "archive member is not the actual compiled object")
    caller = inspect_external_pair(objects["consumer.o"], members["bridge.o"], "archive_bridge")
    bs, bt = read_tables(members["bridge.o"])
    ps, pt = read_tables(members["payload.o"])
    us, ut = read_tables(members["unused.o"])
    bridge = defined_function(bs, bt, {"archive_bridge"})
    imported = exact_global(bt, "archive_payload", False)
    payload = exact_global(pt, "archive_payload", True)
    require(payload["type"] == 1 and payload["size"] == 4 and 0 < payload["section"] < len(ps),
            "provider does not define the actual 32-bit data object")
    stored = span(ps[payload["section"]]["data"], payload["offset"], 4, "archive data object")
    provider_value = int.from_bytes(stored, "little", signed=True)
    require(provider_value == 42,
            "actual archive data payload differs from witness")
    unused = defined_function(us, ut, {"archive_unused"})
    unselected = exact_global(ut, "archive_unselected_dependency", False)
    data_relocations = []
    for section in bs:
        if section["kind"] not in (4, 9) or section["info"] != bridge["section"]:
            continue
        layout = RELA if section["kind"] == 4 else REL
        require(section["link"] in bt and section["entries"] == layout.size and
                section["size"] % layout.size == 0, "invalid data relocation table")
        rows = bt[section["link"]]
        for record in layout.iter_unpack(section["data"]):
            offset, info = record[:2]
            index, typ = info >> 32, info & 0xffffffff
            require(index < len(rows), "data relocation symbol index outside table")
            if (rows[index]["name"] == imported["name"] and rows[index]["section"] == 0 and
                    bridge["offset"] <= offset < bridge["offset"] + bridge["size"]):
                data_relocations.append({"offset": offset, "type": typ, "symbol": imported["name"]})
    require(bool(data_relocations), "actual bridge code lacks data-provider relocation")
    return {"archiveBytes": len(archive), "actualMembers": list(members),
            "memberBytes": {name: len(data) for name, data in members.items()},
            "consumerToBridge": caller, "bridgeImportedData": imported,
            "providerData": payload, "providerValue": provider_value, "bridgeToDataRelocations": data_relocations,
            "unusedDefinedSymbol": unused, "unusedUnresolvedSymbol": unselected}


def link_proof(facts, expected_archive_inputs, expected_selected):
    proof = facts.get("proof", {})
    counts = ("objects", "archiveInputs", "archiveMembersDecoded", "archiveMembersSelected",
              "inputSectionsChecked", "inputSymbolsChecked", "inputRelocationsChecked",
              "sections", "symbols", "relocations", "entryAddress", "textBytes",
              "rodataBytes", "dataBytes", "bssBytes", "executableBytes")
    assert facts.get("schema") == "cxc.native-link-facts.v1" and facts.get("requested") == "cpu", facts
    assert proof.get("scope") == "native-link-scope-v1" and proof.get("target") == "linux-x86_64", proof
    assert proof.get("linker") == "cxclinker" and proof.get("accepted") is True, proof
    assert proof.get("validatedInputs") is True and proof.get("validatedImage") is True, proof
    assert all(type(proof.get(k)) is int and proof[k] >= 0 for k in counts), proof
    assert all(proof[k] > 0 for k in ("objects", "sections", "symbols", "textBytes", "entryAddress",
                                      "inputSectionsChecked", "inputSymbolsChecked", "executableBytes")), proof
    assert proof["archiveInputs"] == expected_archive_inputs and proof["archiveMembersSelected"] == expected_selected, proof
    assert proof["archiveMembersSelected"] <= proof["archiveMembersDecoded"], proof
    runtime_counts = ("runtimeMemberRequests", "runtimeMemberHits", "runtimeMembersBuilt",
                      "runtimeCoreObjects", "runtimeSupportObjects", "runtimeEhMembers",
                      "runtimeRttiMembers", "runtimeTlsFileBytes", "runtimeTlsMemoryBytes",
                      "runtimeTlsBlockBytes", "runtimeTlsRelocations")
    assert proof.get("runtimeScope") == "native-runtime-scope-v1", proof
    assert all(type(proof.get(k)) is int and proof[k] >= 0 for k in runtime_counts), proof
    assert type(proof.get("runtimeTlsStartup")) is bool, proof
    assert proof["runtimeMemberRequests"] >= proof["runtimeMemberHits"], proof
    assert proof["runtimeMembersBuilt"] == proof["runtimeMemberRequests"] - proof["runtimeMemberHits"], proof
    assert proof["runtimeCoreObjects"] + proof["runtimeSupportObjects"] <= proof["objects"], proof
    assert proof["runtimeTlsFileBytes"] <= proof["runtimeTlsMemoryBytes"], proof
    if proof["runtimeTlsStartup"]:
        assert 0 < proof["runtimeTlsMemoryBytes"] <= proof["runtimeTlsBlockBytes"], proof
    else:
        assert all(proof[k] == 0 for k in ("runtimeTlsFileBytes", "runtimeTlsMemoryBytes",
                                          "runtimeTlsBlockBytes", "runtimeTlsRelocations")), proof
    return proof


def accepted_link_facts(facts, data, expected_archive_inputs, expected_selected):
    proof = link_proof(facts, expected_archive_inputs, expected_selected)
    image = executable_observation(data)
    assert proof["executableBytes"] == image["imageBytes"] and proof["entryAddress"] == image["entryAddress"], (proof, image)
    return image
