#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read genuine importer evidence and independently match BMI and ELF identity."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute
from s12_native_abi_elf import inspect_external_pair
from s17_native_provider_observe import read_bmi

SCOPE = "native-module-importer-v1"
SCHEMA = "cxc.native-module-importer.v1"


def importer_observation(report, source, obj, bmi, provider):
    assert report.get("schema") == SCHEMA and report.get("scope") == SCOPE, report
    assert report.get("accepted") is True and report.get("validatedBmis") is True and report.get("validatedObject") is True, report
    assert report.get("safety") == "ordinary-native" and report.get("bodySafety") == "unproved", report
    assert report.get("target") == "linux-x64" and report.get("cxxEdition") == 26, report
    for field, expected in (("source", source), ("object", obj)):
        assert absolute(report[field], source.parent) == expected, (field, report)
    actual = read_bmi(bmi.read_bytes())
    assert actual["module"] == "sdk_provider" and actual["privateFunctions"] == 1 and actual["exportedFunctions"] == 1
    assert actual["exportRecords"][0]["name"] == "public_choose"
    assert actual["exportRecords"][0]["symbol"] == "public_choose"
    assert actual["exportRecords"][0]["returnType"] == "i32" and actual["exportRecords"][0]["parameterTypes"] == ["i32"]
    assert actual["exportRecords"][0]["noexcept"] is True
    expected = {"objectBytes": obj.stat().st_size, "importRequests": 2, "modulesLoaded": 1,
                "moduleReuses": 1, "bmiBytes": bmi.stat().st_size, "bmiRecordsRead": 1,
                "importedFunctions": 1, "typedBindings": 1, "importedCalls": 2}
    for key, value in expected.items():
        assert type(report.get(key)) is int and report[key] == value, (key, report, expected)
    assert len(report["modules"]) == 1, report
    module = report["modules"][0]
    assert module["name"] == actual["module"] and module["cxxEdition"] == 26
    assert absolute(module["bmi"], source.parent) == bmi, module
    assert module["exportedFunctions"] == actual["exportedFunctions"] and module["bmiBytes"] == actual["bmiBytes"], module
    assert report["importedSymbols"] == ["public_choose"], report
    identity = inspect_external_pair(obj.read_bytes(), provider.read_bytes(), "public_choose")
    assert len(identity["externalCallRelocations"]) == 2, identity
    return {"actualBmi": actual, "identity": identity, "importerProof": report}
