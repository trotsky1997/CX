#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only observation of emitted ELF64/x86-64 relocatable function calls.

This small fixture reader is not a loader, linker, or object generator. It
never writes, patches, links or executes its input. It requires the normal
ELF section-table representation used by the Native compiler on Linux x64,
and only extracts the witnesses needed by the independent dogfood.
"""
from struct import Struct

ELF_HEADER = Struct("<16sHHIQQQIHHHHHH")
SECTION = Struct("<IIQQQQIIQQ")
SYMBOL = Struct("<IBBHQQ")
RELA = Struct("<QQq")
REL = Struct("<QQ")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def span(data, offset, size, label):
    require(0 <= offset <= len(data) and 0 <= size <= len(data) - offset,
            f"{label} is outside file bounds")
    return data[offset:offset + size]


def string_at(data, offset):
    require(0 <= offset < len(data), "string table index is outside bounds")
    end = data.find(b"\0", offset)
    require(end >= offset, "unterminated string table item")
    return data[offset:end].decode("utf-8", errors="strict")


def read_tables(data):
    """Read bounded relocatable ELF metadata; no mutation or loading."""
    header = ELF_HEADER.unpack(span(data, 0, ELF_HEADER.size, "ELF header"))
    ident, kind, machine, version, _, _, shoff, _, ehsize, _, phnum, shentsize, shnum, shstrndx = header
    require(ident[:7] == b"\x7fELF\x02\x01\x01", "expected ELF64 little-endian version 1")
    require(kind == 1 and machine == 62 and version == 1 and phnum == 0,
            "expected relocatable x86-64 object, not an executable")
    require(ehsize == ELF_HEADER.size and shentsize == SECTION.size and
            shnum > 0 and 0 < shstrndx < shnum, "invalid section table dimensions")
    table = span(data, shoff, shnum * shentsize, "section table")
    sections = []
    for raw in SECTION.iter_unpack(table):
        name, kind, flags, _, offset, size, link, info, align, entsize = raw
        if kind != 8:  # SHT_NOBITS occupies no file bytes.
            payload = span(data, offset, size, "section payload")
        else:
            payload = b""
        sections.append({"nameOffset": name, "kind": kind, "flags": flags,
                         "size": size, "link": link, "info": info,
                         "entries": entsize, "data": payload})
    st = sections[shstrndx]
    require(st["kind"] == 3, "section names do not reference a string table")
    for section in sections:
        section["name"] = string_at(st["data"], section["nameOffset"])
    symbols = {}
    for index, section in enumerate(sections):
        if section["kind"] != 2:  # SHT_SYMTAB
            continue
        require(section["entries"] == SYMBOL.size and section["size"] % SYMBOL.size == 0,
                "malformed symbol table")
        require(section["link"] < len(sections) and sections[section["link"]]["kind"] == 3,
                "symbol strings do not reference a string table")
        strings = sections[section["link"]]["data"]
        rows = []
        for name, info, _, sec, offset, size in SYMBOL.iter_unpack(section["data"]):
            rows.append({"name": string_at(strings, name), "type": info & 15,
                         "section": sec, "offset": offset, "size": size, "binding": info >> 4})
        symbols[index] = rows
    require(bool(symbols), "missing real symbol table")

    return sections, symbols


def defined_function(sections, symbols, names):
    matches = [sym for rows in symbols.values() for sym in rows
               if sym["name"] in names and sym["type"] == 2 and
               0 < sym["section"] < len(sections)]
    require(len(matches) == 1, "expected one defined function symbol")
    sym = matches[0]
    section = sections[sym["section"]]
    require(bool(section["flags"] & 4) and sym["size"] > 0 and
            sym["offset"] + sym["size"] <= section["size"],
            "function is not an in-bounds executable section extent")
    return sym


def call_relocations(sections, symbols, caller, callee_name, external=False, *, minimum_calls=2):
    """Observe actual E8 call relocations within a real caller extent."""
    total_relocations = 0
    calls = []
    for section in sections:
        if section["kind"] not in (4, 9):  # SHT_RELA/SHT_REL
            continue
        layout = RELA if section["kind"] == 4 else REL
        require(section["entries"] == layout.size and section["size"] % layout.size == 0,
                "malformed relocation table")
        require(section["link"] in symbols and 0 < section["info"] < len(sections),
                "relocation table lacks valid symbol and target section")
        target = sections[section["info"]]
        rows = symbols[section["link"]]
        for record in layout.iter_unpack(section["data"]):
            offset, info = record[:2]
            symbol, relocation = info >> 32, info & 0xffffffff
            require(symbol < len(rows), "relocation symbol index is outside table")
            require(offset < target["size"], "relocation offset is outside target section")
            total_relocations += 1
            if (section["info"] == caller["section"] and
                    rows[symbol]["name"] == callee_name and relocation in (2, 4) and
                    (not external or (rows[symbol]["section"] == 0 and rows[symbol]["binding"] == 1)) and
                    caller["offset"] < offset and
                    offset + 4 <= caller["offset"] + caller["size"]):
                # A PC-relative relocation to the selected callee must occupy
                # the emitted four-byte direct-call displacement field, not
                # merely be some relocation elsewhere in the object.
                require(offset + 4 <= len(target["data"]), "call displacement truncated")
                if target["data"][offset - 1] != 0xE8:
                    continue
                addend = record[2] if len(record) == 3 else int.from_bytes(
                    target["data"][offset:offset + 4], "little", signed=True)
                require(addend == -4, "direct call relocation has wrong end-relative addend")
                calls.append({"section": target["name"], "offset": offset,
                              "type": relocation, "symbol": rows[symbol]["name"],
                              "addend": addend, "opcode": "e8"})
    require(type(minimum_calls) is int and minimum_calls > 0, "invalid expected minimum call count")
    require(len({(c["section"], c["offset"]) for c in calls}) >= minimum_calls,
            f"missing {minimum_calls} distinct emitted calls to the real callee")
    return total_relocations, calls


def inspect_object(data, caller_names, callee_names):
    """Return actual byte/section/symbol/relocation observations only."""
    sections, symbols = read_tables(data)
    caller = defined_function(sections, symbols, caller_names)
    callee = defined_function(sections, symbols, callee_names)
    total_relocations, calls = call_relocations(sections, symbols, caller, callee["name"])
    # Keep the pre-existing independent S11 observation shape.
    caller = {key: value for key, value in caller.items() if key != "binding"}
    callee = {key: value for key, value in callee.items() if key != "binding"}
    return {"objectBytes": len(data), "elfType": "ET_REL", "machine": "EM_X86_64",
            "sectionCount": len(sections), "executableBytes": sum(
                sec["size"] for sec in sections if sec["flags"] & 4),
            "symbolCount": sum(map(len, symbols.values())),
            "relocationCount": total_relocations, "caller": caller, "callee": callee,
            "directCallRelocations": calls}
