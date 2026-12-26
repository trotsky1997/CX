#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual assembly boundary checks for two independent installed SDK profiles."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute,flag_path,FORBIDDEN
from s15_native_sdk_layout import actual_sdk_report,MODULE_BMI,MODULE_OBJECT
from s16_native_sdk_install import trusted_install_staging
from s17_native_provider_observe import read_bmi
from s11_native_machine_elf import read_tables,defined_function
from s12_native_abi_elf import inspect_external_pair

CORE=("core",)
MODULAR=("core","modules")


def assembly_report(report, root, installed, selected):
    driver=root/"bin/cxc"
    actual_sdk_report(report,root,driver,installed=installed,selected=selected)
    if "modules" not in selected:
        assert "modules" not in report["components"]
        assert all(report["work"][k]==0 for k in ("moduleBmiBytes","moduleObjectBytes","moduleRecords"))
        return {"discovery":report}
    bmi,obj=root/MODULE_BMI,root/MODULE_OBJECT
    decoded=read_bmi(bmi.read_bytes())
    assert decoded["module"]=="cx.sdk" and decoded["cxxEdition"]==23
    assert decoded["typedDeclarations"]==decoded["exportedFunctions"]==2 and decoded["privateFunctions"]==0
    assert {row["symbol"] for row in decoded["exportRecords"]}=={"cx_sdk_min","cx_sdk_max"}
    for row in decoded["exportRecords"]:
        assert row["name"]==row["symbol"] and row["linkage"]=="C" and row["attachment"]=="global-module"
        assert row["parameterTypes"]==["i32","i32"] and row["returnType"]=="i32" and row["noexcept"] is True
    sections,symbols=read_tables(obj.read_bytes())
    exports={name:defined_function(sections,symbols,{name}) for name in ("cx_sdk_min","cx_sdk_max")}
    assert all(row["binding"]==1 for row in exports.values())
    assert len({(row["section"],row["offset"]) for row in exports.values()})==2
    return {"discovery":report,"bmi":decoded,"objectSymbols":exports}


def install_trace(records, installer, raw_cxc, root, cwd, modular):
    driver=root/"bin/cxc"
    stages=set()
    compiled={}
    for row in records:
        exe=absolute(row["exe"],cwd);argv=row["argv"]
        assert not FORBIDDEN.search(exe.name) and exe.name not in ("as","ar","llvm-ar","llvm-as"),row
        assert "--linker=cxclinker" not in argv,row
        if exe.name in ("cxc","cxcfronted"):
            stage=trusted_install_staging(exe,root)
            assert exe in (raw_cxc,driver) or stage is not None,row
            if stage:stages.add(stage)
            if "-c" in argv:
                assert stage is not None and "--backend=native" in argv and "--compile-device=cpu" in argv,row
                src=[absolute(a,cwd) for a in argv if a.endswith((".cpp",".cppm"))]
                assert len(src)==1 and src[0] not in compiled
                compiled[src[0]]=(argv,stage)
    assert len(stages)==1
    stage=next(iter(stages))
    runtime={installer.parent/"runtime/memory.cpp",installer.parent/"runtime/string.cpp"}
    module=installer.parent/"native-minimal/modules/cx.sdk.cppm"
    assert compiled.keys()==runtime|({module} if modular else set()),compiled.keys()
    for src in runtime:
        argv,actual=compiled[src]
        assert actual==stage and flag_path(argv,"-o",cwd)==stage/"build"/(src.stem+".obj")
        assert "--strict" not in argv and "--module-provider=cx.sdk" not in argv
    if modular:
        argv,actual=compiled[module]
        assert actual==stage and "--strict" in argv and "--module-provider=cx.sdk" in argv and "-std=c++23" in argv
        assert flag_path(argv,"-o",cwd)==stage/MODULE_OBJECT
        assert flag_path(argv,"--module-bmi",cwd)==stage/MODULE_BMI
        assert flag_path(argv,"--module-facts",cwd)==stage/"build/module.json"
        assert flag_path(argv,"--safety-report",cwd)==stage/"build/module.jsonl"
    return {"runtimeCompiles":len(runtime),"moduleProviderCompiles":int(modular),"archiveExternalInvocations":0}


def optional_paths(activity, root, selected):
    expected={str(root/MODULE_BMI),str(root/MODULE_OBJECT)}
    paths={path for row in activity for path in row["opened"]}
    if selected:
        assert expected<=paths,(expected-paths,activity)
    else:
        assert not (expected&paths),activity
    return sorted(expected&paths)


def module_call_witness(importer,provider):
    witnesses={name:inspect_external_pair(importer.read_bytes(),provider.read_bytes(),name)
               for name in ("cx_sdk_min","cx_sdk_max")}
    fields={(r["section"],r["offset"]) for w in witnesses.values() for r in w["externalCallRelocations"]}
    assert all(len(w["externalCallRelocations"])==2 for w in witnesses.values()) and len(fields)==4
    return witnesses
