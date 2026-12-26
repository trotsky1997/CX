#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only evidence checks for actual S34 closed group and installed module."""
from pathlib import Path
from s11_native_machine_elf import read_tables,defined_function,call_relocations
from s17_native_provider_observe import read_bmi

EXPORTS={"cx_core_byte_in_range":["u32"],"cx_core_capacity_in_range":["i32"]}

def ownership_observation(report,sources,obj,policy,summary):
    assert report["schema"]=="cxc.native-ownership-facts.v1"
    assert report["scope"]=="native-interprocedural-ownership-v1"
    assert report["accepted"] is True and report["bodySafety"]=="proved-closed-source"
    assert report["target"]=="linux-x64" and report["cxxEdition"]==26
    assert [Path(p).resolve() for p in report["sources"]]==sources
    assert Path(report["object"]).resolve()==obj and report["objectBytes"]==obj.stat().st_size
    assert policy["backend"]=="native" and policy["mode"]==1
    assert summary["accepted"] and summary["unsafe"]==summary["errors"]==0
    assert summary["arrayLayoutChecks"]>0 and summary["arrayReadChecks"]>0 and summary["arrayPhysicalRegions"]>=4
    work=report["work"]
    assert work["translationUnits"]==2 and work["functions"]==3 and work["crossUnitEdges"]==2
    assert work["summaryBuilds"]==3 and work["summaryReuses"]==work["edges"]==2
    assert work["borrowParameterChecks"]>0 and work["borrowArgumentChecks"]>0 and work["borrowReadChecks"]>0
    functions={row["name"]:row for row in report["functions"]}
    assert set(functions)=={"core_header_seed","core_header_read","main"}
    seed,borrow,main=(functions[k] for k in ("core_header_seed","core_header_read","main"))
    assert (seed["unitIndex"],borrow["unitIndex"],main["unitIndex"])==(0,0,1)
    assert seed["result"]==borrow["result"]==main["result"]==1 and seed["parameters"]==[] and borrow["parameters"]==[5] and main["parameters"]==[]
    assert seed["noexcept"] and borrow["noexcept"]
    edges={(row["caller"],row["callee"]) for row in report["edges"]}
    assert edges=={(main["symbolId"],seed["symbolId"]),(main["symbolId"],borrow["symbolId"])}
    sections,symbols=read_tables(obj.read_bytes());f=defined_function(sections,symbols,{"main"})
    actual=[]
    for name in ("core_header_seed","core_header_read"):
        defined_function(sections,symbols,{name})
        _,calls=call_relocations(sections,symbols,f,name,minimum_calls=1)
        assert len(calls)==1
        actual+=calls
    return {"work":work,"physicalCrossCalls":actual,"objectBytes":obj.stat().st_size}

def module_observation(report,bmi,obj,importer,header,dependencies,include_root):
    decoded=read_bmi(bmi.read_bytes())
    assert decoded["module"]=="cx.core" and decoded["target"]=="linux-x64" and decoded["cxxEdition"]==23
    exports={row["name"]:row for row in decoded["exportRecords"]}
    assert set(exports)==set(EXPORTS)
    for name,params in EXPORTS.items():
        row=exports[name]
        assert row["symbol"]==name and row["linkage"]=="C" and row["attachment"]=="global-module"
        assert row["returnType"]=="bool" and row["parameterTypes"]==params and row["noexcept"] is True
    ms,sy=read_tables(obj.read_bytes())
    for name in EXPORTS:defined_function(ms,sy,{name})
    assert report["schema"]=="cxc.native-module-importer.v1" and report["accepted"] is True
    assert report["bodySafety"]=="unproved" and report["safety"]=="ordinary-native" and report["validatedBmis"] is True
    assert report["cxxEdition"]==23 and report["importRequests"]==1 and report["modulesLoaded"]==1
    assert report["bmiBytes"]==bmi.stat().st_size and report["bmiRecordsRead"]==report["typedBindings"]==report["importedFunctions"]==2
    assert report["importedCalls"]==4 and set(report["importedSymbols"])==set(EXPORTS)
    ims,isy=read_tables(importer.read_bytes());main=defined_function(ims,isy,{"main"})
    calls=[]
    for name in EXPORTS:
        _,rows=call_relocations(ims,isy,main,name,external=True,minimum_calls=2)
        assert len(rows)==2
        calls+=rows
    _,rows=call_relocations(ims,isy,main,"core_header_value",external=True,minimum_calls=1)
    assert len(rows)==1
    hs,hsy=read_tables(header.read_bytes());defined_function(hs,hsy,{"core_header_value"})
    assert dependencies["schema"]=="cxc.native-tu-dependencies.v1" and dependencies["accepted"] is True
    assert Path(dependencies["object"]).resolve()==header and dependencies["objectBytes"]==header.stat().st_size
    declared={Path(item["path"]).resolve() for item in dependencies["inputs"]}
    for name in ("cx/core.hpp","cx/core/byte_buffer.hpp","cx/core/bounded_utf8.hpp"):
        assert (include_root/name).resolve() in declared,(name,declared)
    return {"module":decoded,"importedCalls":calls,"headerCall":rows,"headerInputCount":len(declared),
            "objects":[{"path":str(p),"bytes":p.stat().st_size} for p in (obj,importer,header)]}
