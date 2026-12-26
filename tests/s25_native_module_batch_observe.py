#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent read-only module batch physical/typed identity observations."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute
from s11_native_machine_elf import read_tables, defined_function
from s12_native_abi_elf import inspect_external_pair
from s17_native_provider_observe import read_bmi

MODULES = {"sample_alpha": ("alpha","alpha_choose","alpha_private"),
           "sample_beta": ("beta","beta_choose","beta_private")}


def provider_identity(module, source, obj, bmi):
    package, exported, private = MODULES[module]
    assert source.parent.name == package
    assert obj.is_file() and bmi.is_file() and obj != bmi
    decoded=read_bmi(bmi.read_bytes())
    assert decoded["module"]==module and decoded["target"]=="linux-x64" and decoded["cxxEdition"]==26
    assert decoded["typedDeclarations"]==2 and decoded["privateFunctions"]==1 and decoded["exportedFunctions"]==1
    assert decoded["bmiReadRecords"]==1
    [rec]=decoded["exportRecords"]
    assert rec["name"]==rec["symbol"]==exported and rec["returnType"]=="i32"
    assert rec["parameterTypes"]==["i32"] and rec["linkage"]=="C" and rec["attachment"]=="global-module" and rec["noexcept"] is True
    assert absolute(rec["file"],source.parent)==source and rec["line"]==6
    sections,symbols=read_tables(obj.read_bytes())
    symbol=defined_function(sections,symbols,{exported})
    assert symbol["binding"]==1
    other={v[1] for k,v in MODULES.items() if k!=module}
    assert not any(row["name"] in other and row["binding"]==1 and row["section"]>0
                   for rows in symbols.values() for row in rows)
    private_symbols=[row for rows in symbols.values() for row in rows
                     if private in row["name"] and row["type"]==2 and 0<row["section"]<len(sections)]
    assert all(row["binding"]==0 for row in private_symbols)
    return {"bmi":decoded,"objectBytes":obj.stat().st_size,"definition":symbol,"privateSymbols":private_symbols}


def importer_identity(obj, providers):
    assert providers.keys()==MODULES.keys()
    assert len({obj,*(p["object"] for p in providers.values())})==3
    assert len({p["bmi"] for p in providers.values()})==2
    data=obj.read_bytes()
    witnesses={}
    for module,p in providers.items():
        symbol=MODULES[module][1]
        witness=inspect_external_pair(data,p["object"].read_bytes(),symbol)
        assert len(witness["externalCallRelocations"])==2
        witnesses[module]=witness
    # The calls must have four physically distinct displacement fields.
    fields={(r["section"],r["offset"]) for w in witnesses.values() for r in w["externalCallRelocations"]}
    assert len(fields)==4
    return witnesses


def import_receipt(report, source, obj, providers, staged_object):
    assert report["schema"]=="cxc.native-module-importer.v1" and report["scope"]=="native-module-importer-v1"
    assert report["accepted"] is True and report["validatedBmis"] is True and report["validatedObject"] is True
    assert report["bodySafety"]=="unproved" and report["safety"]=="ordinary-native"
    assert report["target"]=="linux-x64" and report["cxxEdition"]==26
    assert absolute(report["source"],source.parent)==source and absolute(report["object"],source.parent)==staged_object
    expected={"objectBytes":obj.stat().st_size,"importRequests":3,"modulesLoaded":2,"moduleReuses":1,
              "bmiBytes":sum(p["bmi"].stat().st_size for p in providers.values()),
              "bmiRecordsRead":0,"bmiReads":0,"bmiBytesRead":0,"bmiRecordsBound":2,"batchBmiReuses":2,"importedFunctions":2,"typedBindings":2,"importedCalls":4}
    assert all(type(report.get(k)) is int and report[k]==v for k,v in expected.items()),report
    assert set(report["importedSymbols"])=={v[1] for v in MODULES.values()} and len(report["importedSymbols"])==2
    assert len(report["modules"])==2 and {r["name"] for r in report["modules"]}==MODULES.keys()
    for row in report["modules"]:
        p=providers[row["name"]]
        assert absolute(row["bmi"],source.parent)==p["stagedBmi"]
        assert row["cxxEdition"]==26 and row["exportedFunctions"]==1 and row["bmiBytes"]==p["bmi"].stat().st_size
    return report


def parse_request(data):
    """Read actual producer input TSV, no reconstruction of batch/group rows."""
    lines=data.splitlines()
    assert lines and lines[0]=="cxc-native-module-batch/1"
    rows=[]
    for line in lines[1:]:
        cols=line.split("\t")
        if cols[0]=="provider":
            assert len(cols)==7
            _,module,source,obj,bmi,facts,safety=cols
            assert module in MODULES
            rows.append({"kind":"provider","module":module,"source":source,"object":obj,
                         "bmi":bmi,"facts":facts,"safetyReport":safety})
        else:
            assert cols[0]=="importer" and len(cols)==5
            _,source,obj,facts,imports=cols
            rows.append({"kind":"importer","source":source,"object":obj,"facts":facts,
                         "imports":imports.split(",")})
    assert len(rows)==3 and [r["kind"] for r in rows]==["provider","provider","importer"]
    assert {r["module"] for r in rows[:2]}==MODULES.keys()
    assert set(rows[-1]["imports"])==MODULES.keys() and len(rows[-1]["imports"])==2
    files=[]
    for row in rows:
        assert Path(row["source"]).is_absolute()
        for key in ("object","bmi","facts","safetyReport"):
            if key in row:
                assert Path(row[key]).is_absolute()
                files.append(row[key])
    assert len(set(files))==len(files)
    assert len({Path(file).parent for file in files})==1
    return rows


def batch_observation(report, rows, providers, importer):
    assert report["schema"]=="cxc.native-module-batch.v1" and report["scope"]=="native-module-batch-v1"
    assert report["accepted"] is True and report["validatedBmis"] is True and report["validatedObjects"] is True
    assert report["target"]=="linux-x64" and report["cxxEdition"]==26
    assert report["safety"]=="ordinary-native" and report["bodySafety"]=="unproved"
    bmi_bytes=sum(p["bmi"].stat().st_size for p in providers.values())
    expected={"providerUnits":2,"importerUnits":1,"unitsCompiled":3,"bmiWrites":2,
              "bmiReads":2,"bmiReadRecords":2,"bmiWriteRecords":2,"bmiBytesRead":bmi_bytes,"bmiBytesWritten":bmi_bytes,"bmiReuses":2,"importRequests":3,
              "moduleReuses":1,"typedBindings":2,"importedCalls":4,
              "objectBytes":sum(p["object"].stat().st_size for p in providers.values())+importer.stat().st_size}
    assert all(type(report.get(k)) is int and report[k]==v for k,v in expected.items()),(report,expected)
    assert len(report["units"])==3
    for actual,row in zip(report["units"],rows):
        assert all(actual[k]==v for k,v in row.items()),(actual,row)
        if row["kind"]=="provider":
            p=providers[row["module"]]
            assert actual["objectBytes"]==p["object"].stat().st_size
            assert actual["bmiBytes"]==p["bmi"].stat().st_size and actual["exportedFunctions"]==1
        else:
            assert actual["objectBytes"]==importer.stat().st_size
            assert actual["importRequests"]==3 and actual["bmiReuses"]==2
            assert actual["typedBindings"]==2 and actual["importedCalls"]==4
    return report
