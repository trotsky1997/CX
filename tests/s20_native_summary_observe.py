#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe actual source-group ownership facts and physical emitted call identities."""
from s01_native_first_dogfood_cli import absolute
from s11_native_machine_elf import read_tables, defined_function, call_relocations

SCHEMA = "cxc.native-ownership-facts.v1"
SCOPE = "native-interprocedural-ownership-v1"
COUNTERS = ("translationUnits", "functions", "edges", "crossUnitEdges", "summaryBuilds", "summaryReuses",
            "borrowParameterChecks", "borrowArgumentChecks", "borrowForwardChecks", "borrowReadChecks")


def ownership_observation(report, sources, obj, project):
    assert report["schema"] == SCHEMA and report["scope"] == SCOPE and report["accepted"] is True, report
    assert report["target"] == "linux-x64" and report["cxxEdition"] == 26 and report["bodySafety"] == "proved-closed-source"
    assert [absolute(p, project) for p in report["sources"]] == sources, report
    assert absolute(report["object"], project) == obj and report["objectBytes"] == obj.stat().st_size, report
    work = report["work"]
    assert all(type(work.get(key)) is int and work[key] >= 0 for key in COUNTERS), work
    assert work["translationUnits"] == len(sources) == 2 and work["functions"] == 3, work
    assert work["crossUnitEdges"] == 2 and work["edges"] == 4, work
    assert work["summaryBuilds"] == work["functions"] == 3 and work["summaryReuses"] == work["edges"] == 4, work
    functions = {row["name"]: row for row in report["functions"]}
    assert set(functions) == {"choose_count", "_Z11relay_countRKi", "main"} and len(report["functions"]) == 3
    provider_summary, relay_summary, main_summary = (functions[n] for n in ("choose_count", "_Z11relay_countRKi", "main"))
    assert len({row["symbolId"] for row in functions.values()}) == 3, functions
    assert (provider_summary["unitIndex"], relay_summary["unitIndex"], main_summary["unitIndex"]) == (0, 1, 1), functions
    for row in (provider_summary, relay_summary):
        assert row["result"] == 1 and row["parameters"] == [5] and row["noexcept"] is True, row
    assert main_summary["result"] == 1 and main_summary["parameters"] == [], main_summary
    edges = [(row["caller"], row["callee"]) for row in report["edges"]]
    assert len(edges) == 4 and edges.count((relay_summary["symbolId"], provider_summary["symbolId"])) == 2 and edges.count((main_summary["symbolId"], relay_summary["symbolId"])) == 2, edges
    assert all(work[key] > 0 for key in ("borrowParameterChecks", "borrowArgumentChecks", "borrowForwardChecks", "borrowReadChecks")), work
    # Native -O0 physical calls: the two source files are semantically
    # distinct, with real provider and consumer definitions in one checked
    # emitted object. No separately supplied object or summary can substitute.
    sections, symbols = read_tables(obj.read_bytes())
    provider = defined_function(sections, symbols, {"choose_count"})
    relay = defined_function(sections, symbols, {"_Z11relay_countRKi"})
    main = defined_function(sections, symbols, {"main"})
    assert provider["binding"] == 1 and relay["binding"] == 1, (provider, relay)
    _, cross_calls = call_relocations(sections, symbols, relay, provider["name"])
    _, local_calls = call_relocations(sections, symbols, main, relay["name"])
    assert len(cross_calls) == 2 and len(local_calls) == 2, (cross_calls, local_calls)
    return {"ownershipFacts": report, "providerSymbol": provider, "relaySymbol": relay,
            "mainSymbol": main, "crossSourceCallRelocations": cross_calls, "localCallRelocations": local_calls}
