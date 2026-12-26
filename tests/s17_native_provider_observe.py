#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only, bounded S17 BMI evidence; never imports or executes BMI bytes."""
from pathlib import Path
import re

from s01_native_first_dogfood_cli import absolute
from s11_native_machine_elf import read_tables, defined_function, require
from s17_native_provider_trace import MODULE

MAGIC = b"CXCBMI17"
SCOPE = "native-module-provider-v1"
MAX_BYTES = 4 * 1024 * 1024
MAX_RECORDS = 4096
MAX_STRING = 4096
TYPE = ("void", "i32", "u32", "bool")


def read_bmi(data):
    """Independently observe the emitted provider metadata representation."""
    require(36 <= len(data) <= MAX_BYTES, "BMI has invalid byte extent")
    at = 0

    def take(count):
        nonlocal at
        require(0 <= count <= len(data) - at, "BMI field exceeds byte extent")
        value = data[at:at + count]
        at += count
        return value

    def word():
        return int.from_bytes(take(4), "little")

    def string():
        count = word()
        require(0 < count <= MAX_STRING, "BMI string exceeds supported extent")
        return take(count).decode("utf-8", "strict")

    require(take(8) == MAGIC, "not a Native provider BMI")
    require(word() == 1, "unsupported provider BMI version")
    require(word() == 1, "unsupported provider BMI target")
    edition, typed, private, public = word(), word(), word(), word()
    module = string()
    require(edition in (20, 23, 26, 29) and 0 < public <= MAX_RECORDS and
            0 <= private <= MAX_RECORDS - public and typed == private + public,
            "inconsistent provider BMI counts")
    require(bool(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*(?:\.[A-Za-z_][A-Za-z_0-9]*)*", module)),
            "invalid provider module name")
    exports = []
    seen = set()
    for _ in range(public):
        name, symbol, file = string(), string(), string()
        line, column = word(), word()
        result, noexcept = take(1)[0], take(1)[0]
        params = word()
        require(name == symbol and name not in seen and bool(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", name)) and
                line > 0 and column > 0 and result < len(TYPE) and noexcept in (0, 1) and params <= 64,
                "unsupported or duplicate provider export record")
        tags = take(params)
        require(all(0 < tag < len(TYPE) for tag in tags), "invalid provider parameter type tag")
        seen.add(name)
        exports.append({"name": name, "symbol": symbol, "returnType": TYPE[result],
                        "parameterTypes": [TYPE[tag] for tag in tags], "file": file,
                        "line": line, "column": column, "linkage": "C",
                        "attachment": "global-module", "noexcept": bool(noexcept)})
    require(at == len(data), "BMI has trailing record bytes")
    return {"scope": SCOPE, "module": module, "target": "linux-x64", "cxxEdition": edition,
            "typedDeclarations": typed, "privateFunctions": private, "exportedFunctions": public,
            "bmiBytes": len(data), "bmiReadRecords": len(exports), "exportRecords": exports}


def provider_observation(facts, inspection, source, obj, bmi):
    """Compare real provider facts, public readback, raw BMI and ELF object."""
    assert facts.get("schema") == "cxc.native-module-provider.v1" and inspection.get("schema") == "cxc.native-module-bmi.v1", (facts, inspection)
    decoded = read_bmi(bmi.read_bytes())
    for report in (facts, inspection):
        assert report.get("accepted") is True and report.get("validatedBmi") is True, report
        assert all(report.get(key) == value for key, value in decoded.items()), (report, decoded)
        assert all(type(report.get(key)) is int for key in ("typedDeclarations", "privateFunctions",
                   "exportedFunctions", "cxxEdition", "bmiBytes", "bmiReadRecords")), report
    assert decoded["module"] == MODULE and decoded["cxxEdition"] == 26, decoded
    assert decoded["typedDeclarations"] == 2 and decoded["privateFunctions"] == 1 and decoded["exportedFunctions"] == 1
    assert decoded["bmiReadRecords"] == facts.get("bmiWriteRecords") == 1 and type(facts.get("bmiWriteRecords")) is int
    record = decoded["exportRecords"][0]
    assert record["name"] == record["symbol"] == "public_choose" and record["linkage"] == "C", record
    assert record["attachment"] == "global-module", record
    assert record["returnType"] == "i32" and record["parameterTypes"] == ["i32"] and record["noexcept"] is True, record
    assert absolute(record["file"], source.parent) == source and record["line"] == 7, record
    assert facts.get("validatedObject") is True and type(facts.get("objectBytes")) is int, facts
    for name, expected in (("source", source), ("object", obj), ("bmi", bmi)):
        assert absolute(facts[name], source.parent) == expected, (name, facts)
    object_bytes = obj.read_bytes()
    assert len(object_bytes) == facts["objectBytes"], facts
    sections, symbols = read_tables(object_bytes)
    exported = defined_function(sections, symbols, {"public_choose"})
    assert exported["binding"] == 1, exported
    private = [symbol for rows in symbols.values() for symbol in rows
               if "private_choose" in symbol["name"] and symbol["type"] == 2 and 0 < symbol["section"] < len(sections)]
    assert all(symbol["binding"] == 0 for symbol in private), private
    # The provider metadata records source definitions; the exact emitted
    # local function may be pruned by a legitimate optimization.
    return {"bmi": decoded, "publicObjectSymbol": exported,
            "retainedPrivateObjectSymbols": private, "objectBytes": len(object_bytes)}
