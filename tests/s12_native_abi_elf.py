#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only identity/call witness for separately emitted native ELF objects."""
from s11_native_machine_elf import read_tables, defined_function, call_relocations, require


def inspect_external_pair(consumer, provider, exact_name):
    cs, ct = read_tables(consumer)
    ps, pt = read_tables(provider)
    caller = defined_function(cs, ct, {"main"})
    target = defined_function(ps, pt, {exact_name})
    require(target["binding"] == 1, "provider must define global callable symbol")
    imports = [sym for rows in ct.values() for sym in rows if sym["name"] == exact_name]
    require(len(imports) == 1 and imports[0]["section"] == 0 and imports[0]["binding"] == 1
            and imports[0]["type"] in (0, 2), "consumer must import the same global callable symbol")
    total, calls = call_relocations(cs, ct, caller, exact_name, external=True)
    return {"consumerObjectBytes": len(consumer), "providerObjectBytes": len(provider),
            "consumerSymbol": imports[0], "providerSymbol": target, "caller": caller,
            "consumerRelocationCount": total, "externalCallRelocations": calls}
