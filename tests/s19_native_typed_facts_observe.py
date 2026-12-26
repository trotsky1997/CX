#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read actual typed facts, not source-text reconstructions or synthetic declarations."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute

TYPED_SCHEMA = "cxc.native-typed-facts.v1"
DIAG_SCHEMA = "cxc.native-diagnostic-facts.v1"


def typed_tables(report, source, ordinary):
    assert report["schema"] == TYPED_SCHEMA and report["accepted"] is True
    assert report["frontend"] == "CXCfronted" and report["target"] == "linux-x64" and report["cxxEdition"] == 26
    assert report["safety"] == ("ordinary-native" if ordinary else "strict")
    assert absolute(report["source"], source.parent) == source
    types = {row["id"]: row for row in report["types"]}
    entities = {row["id"]: row for row in report["entities"]}
    assert len(types) == len(report["types"]) > 0 and len(entities) == len(report["entities"]) > 0
    for row in types.values():
        assert row["elementTypeId"] is None or row["elementTypeId"] in types, row
        assert all(item in types for item in row["parameterTypeIds"]), row
    for row in entities.values():
        assert row["typeId"] is None or row["typeId"] in types, row
        assert row["primaryEntityId"] is None or row["primaryEntityId"] in entities, row
    for row in report["declarations"] + report["expressions"]:
        assert row["entityId"] is None or row["entityId"] in entities, row
        assert row["typeId"] is None or row["typeId"] in types, row
        assert isinstance(row["file"], str) and type(row["line"]) is int and type(row["column"]) is int, row
        assert row["line"] > 0 and row["column"] > 0, row
    for row in report["expressions"]:
        conversion = row["conversion"]
        if conversion is not None:
            assert conversion["targetTypeId"] in types and conversion["resultTypeId"] in types, conversion
    work = report["work"]
    for key in ("walkNodes", "typeRequests", "typeRows", "entityRequests", "entityRows", "declarations",
                "expressions", "conversions", "directCalls", "templateInstances", "importedEntities", "dependencies"):
        assert type(work[key]) is int and work[key] >= 0, (key, work)
    assert work["walkNodes"] > 0 and work["typeRows"] == len(types) and work["entityRows"] == len(entities)
    assert work["typeRequests"] >= len(types) and work["entityRequests"] >= len(entities)
    assert work["declarations"] == len(report["declarations"]) and work["expressions"] == len(report["expressions"])
    assert work["directCalls"] == sum(row["directCall"] is True for row in report["expressions"])
    assert work["conversions"] == sum(row["conversion"] is not None for row in report["expressions"])
    assert work["dependencies"] == len(report["dependencies"])
    for key in ("functions", "blocks", "instructions", "symbols"):
        assert key in report["lowering"], report["lowering"]
    return types, entities


def scalar_observation(report, source, sdk):
    types, entities = typed_tables(report, source, False)
    dependencies = {absolute(path, source.parent) for path in report["dependencies"]}
    assert {source.parent / "local.hpp", sdk / "sysroot/usr/include/cstdint",
            sdk / "sysroot/usr/include/stdint.h"}.issubset(dependencies), dependencies
    assert all(p == source.parent / "local.hpp" or p.is_relative_to(sdk / "sysroot/usr/include")
               for p in dependencies), dependencies
    assert report["imports"] == [], report["imports"]
    overloads = [row for row in entities.values() if row["name"] == "select_count"]
    assert len(overloads) == 2 and all(row["defined"] is True and row["imported"] is False for row in overloads), overloads
    overload_ids = {row["id"] for row in overloads}
    calls = [row for row in report["expressions"] if row["directCall"] is True and row["entityId"] in overload_ids]
    assert {row["entityId"] for row in calls} == overload_ids and len(calls) == 2, calls
    assert {row["line"] for row in calls if absolute(row["file"], source.parent) == source} == {13,14}, calls
    formals = {types[types[row["typeId"]]["parameterTypeIds"][0]]["fundamental"] for row in overloads}
    assert formals == {"int", "bool"}, formals
    owner = next(row for row in entities.values() if row["name"] == "owner")
    alias = next(row for row in entities.values() if row["name"] == "alias")
    assert owner["id"] != alias["id"] and owner["typeId"] != alias["typeId"], (owner, alias)
    assert types[owner["typeId"]]["fundamental"] == "int"
    assert types[alias["typeId"]]["elementTypeId"] == owner["typeId"], (owner, alias, types[alias["typeId"]])
    return {"selectedOverloads": overloads, "calls": calls, "owner": owner, "alias": alias,
            "dependencies": sorted(map(str, dependencies)), "work": report["work"]}


def importer_observation(report, source, bmi):
    _, entities = typed_tables(report, source, True)
    assert report["imports"] == [{"name": "sdk_provider", "bmi": str(bmi)}], report["imports"]
    imports = [row for row in entities.values() if row["imported"] is True]
    assert len(imports) == 1 and imports[0]["name"] == "public_choose" and imports[0]["module"] == "sdk_provider", imports
    assert imports[0]["defined"] is not True and not any(row["name"] == "private_choose" for row in entities.values()), entities
    calls = [row for row in report["expressions"] if row["directCall"] is True and row["entityId"] == imports[0]["id"]]
    assert len(calls) == 2 and {row["line"] for row in calls} == {5,6}, calls
    return {"imports": report["imports"], "importedEntity": imports[0], "selectedCalls": calls,
            "dependencies": report["dependencies"], "work": report["work"]}


def diagnostic_observation(report, source, accepted, code=None, line=None, column=None, message=None):
    assert report["schema"] == DIAG_SCHEMA and report["scope"] == "native-production-diagnostics-v1"
    assert report["accepted"] is accepted and type(report["diagnosticCount"]) is int
    assert report["frontend"] == "CXCfronted" and report["target"] == "linux-x64"
    assert absolute(report["source"], source.parent) == source and report["complete"] is True
    assert report["omittedDiagnostics"] == 0
    for key in ("locationQueries", "rangeQueries"):
        assert type(report[key]) is int and report[key] >= 0
    rows = report["diagnostics"]
    assert report["diagnosticCount"] == len(rows)
    if accepted:
        assert rows == [], report
        return rows
    matches = [row for row in rows if row["severity"] == "error" and row["code"] == code and
               row["message"] == message and row["location"] is not None and
               absolute(row["location"]["file"], source.parent) == source and
               row["location"]["line"] == line and row["location"]["column"] == column]
    assert matches, (report, source, code, line, column, message)
    for row in matches:
        if code is None:
            assert row["stage"] == "semantic", row
            extent = row["range"]
            assert extent is not None and extent["source"] == "written-token" and extent["endInclusive"] is True, row
            assert extent["start"] == row["location"], row
            assert absolute(extent["end"]["file"], source.parent) == source
            assert extent["end"]["line"] == line and extent["end"]["column"] == column + len("missing_fact") - 1
        else:
            assert row["stage"] == "strict", row
            # Strict location available, token range not supplied by LowIR.
            assert row["range"] is None, row
    return matches
