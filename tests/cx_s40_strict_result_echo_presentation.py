#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only presentation of retained ordinary SysV result-echo evidence."""
import argparse
import json
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger

MACHINE={"functions":3,"instructions":29,"bytes":83,"stores":8,"returns":3,
         "destructorChecks":11,"callerRelocations":8,"definitions":5,"destinationEchoes":3}
ENTRY={"attempts":5,"definitions":5,"parameters":7,"returns":9,"directCalls":8,
       "mirInstructions":83,"placedDecoded":5,"hiddenResultEchoObserved":3,"hiddenResultEchoUnproved":0}
CASES=(("observe-positive","consumer.cpp",True),("observe-unguarded","unguarded-caller.cpp",False))

def task(evidence,label,caller_name,positive):
    row,origin=evidence.actual(label);assert row["rc"]==3
    directory=origin/(label+"-task");receipt=one_json(directory/"receipt.json")
    assert receipt["schema"]=="cx.strict.task.v2" and receipt["operation"]=="observe"
    assert receipt["status"]=="pending" and receipt["exitCode"]==3 and receipt["directory"]==str(directory)
    assert receipt["compilerExit"]==0 and receipt["compilerActions"]==1 and receipt["discoveryActions"]==2
    assert receipt["programComplete"] is receipt["fullStrict"] is receipt["scopedStrictAccepted"] is receipt["finalAdmission"] is False
    p=Path(receipt["raw"]["program"]).resolve(strict=True);obj=Path(receipt["raw"]["object"]).resolve(strict=True)
    assert p==directory/"program.json" and obj==directory/"program.o"
    program=one_json(p);assert program["schema"]=="cxc.lowir-program-facts.v1" and program["complete"] is False
    assert program["sources"]==receipt["sources"] and [Path(s).name for s in receipt["sources"]]==["provider.cpp",caller_name]
    proof=program["formalProof"];assert receipt["formalProof"]==proof
    assert proof["schema"]=="cxc.native-formal-observation.v1" and proof["scope"]=="native.expected.normal-caller.v1"
    assert proof["status"]==("observed" if positive else "not-applicable") and proof["finalAdmission"] is False
    obligations=proof["obligations"]
    assert tuple(x["id"] for x in obligations)==IDS
    assert [x["state"] for x in obligations]==(["observed" if positive else "not-run"]*8+["pending"]*2)
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==4
    assert graph["scope"]==proof["scope"] and tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*8+["pending"]*2
    machine=program["normalProviderMachine"];entry=program["normalProgramEntryAbi"];layout=program["normalProviderLayoutElf"]
    assert machine["observed"] is entry["observed"] is layout["observed"] is positive
    assert machine["finalAdmission"] is entry["finalAdmission"] is layout["finalAdmission"] is False
    assert entry["generalAbiPending"] is True and layout["imageReused"] is positive
    assert {k:machine[k] for k in MACHINE}=={k:v if positive else 0 for k,v in MACHINE.items()}
    assert {k:entry[k] for k in ENTRY}=={k:v if positive else 0 for k,v in ENTRY.items()}
    if positive:
        assert machine["sealed"] is True and machine["failure"] is entry["failure"] is None
        rows=entry["rows"];assert [x["role"] for x in rows]==["provider"]*3+["caller","tag"]
        assert [x["hiddenResultEcho"] for x in rows]==[True]*3+[False]*2
        assert [x["frameBytes"] for x in rows[:3]]==[16]*3
        assert [x["size"] for x in rows[:3]]==[29,29,25]
        for x in rows[:3]:
            assert x["observed"] and x["returnType"]==x["returnParts"]==0 and x["returnRegister"]==255
            assert x["parameters"][0]=={"type":13,"width":8,"reg":7,"pass":1,"alias":2,"objectBytes":24,"stack":0}
            assert x["parameters"][1]=={"type":8,"width":8,"reg":6,"pass":0,"alias":0,"objectBytes":0,"stack":0}
        assert sum(x["mirInstructions"] for x in rows)==entry["mirInstructions"]
        assert layout["elfBytes"]==obj.stat().st_size and layout["roundtrips"]==1
        assert layout["placedItems"]==layout["decodedItems"]==6
        assert layout["placedBytes"]==layout["decodedBytes"]==48
        assert layout["placedAlignment"]==layout["decodedAlignment"]==16
    else:
        assert machine["sealed"] is False and entry["failure"]=="no-entry-abi" and entry["rows"]==[]
    stdout=(origin/(label+".stdout")).read_text()
    if "--json" in row["argv"]:assert json.loads(stdout)==receipt
    else:
        lines=stdout.splitlines()
        assert "strict: pending (exit 3)" in lines and "operation: observe" in lines
        assert "fullStrict=false" in lines and "scopedStrictAccepted=false" in lines and "finalAdmission=false" in lines
        assert "scope: "+proof["scope"] in lines and "evidence: "+receipt["directory"] in lines
        for item in obligations:
            line=f'obligation: {item["id"]} {item["state"]}'
            if item["reason"]:line+=" "+item["reason"]
            assert line in lines
    return graph,{"label":label,"elapsedNs":row["elapsedNs"],"taskExitCode":3,"proofStatus":proof["status"],
                  "rawProgram":str(p),"rawObject":str(obj),"objectBytes":obj.stat().st_size,
                  "machine":machine,"entryAbi":entry,"layout":layout,"obligations":obligations,
                  "registryRevision":4,"retainedCompileActions":1,"retainedDiscoveryActions":2}

def interop(directory,positive):
    # These are the actual independent lane-owned retained subprocess
    # receipts, not generated calls or independent compiler execution here.
    data=one_json(directory/"observations.json")
    labels={"group-elf":0,"branch-compile":0,"branch-elf":0,"branch-machine":0,
            "independent-link":0,"independent-target":42,"wrong-contract":2}
    for label,rc in labels.items():
        row=data[label];assert row["rc"]==rc and row["elapsedNs"]>0
        assert (directory/(label+".stdout")).is_file() and (directory/(label+".stderr")).is_file()
    group=Path(positive["rawObject"])
    assert str(group) in data["group-elf"]["argv"] and str(group) in data["independent-link"]["argv"]
    assert str(directory/"branch.o") in data["branch-compile"]["argv"]
    assert str(directory/"branch.o") in data["independent-link"]["argv"]
    assert str(directory/"probe.S") in data["independent-link"]["argv"]
    exe=directory/"probe"
    assert exe.stat().st_size==data["independent-link"]["imageBytes"]
    assert data["independent-target"]["argv"]==[str(exe)]
    assert data["wrong-contract"]["argv"]==[str(exe),"wrong-contract"]
    assert data["verifiedCases"]==5 and len(data["symbols"])==4 and len(set(data["symbols"]))==4
    typed=one_json(directory/"branch.typed.json")
    assert typed["accepted"] and typed["safety"]=="ordinary-native"
    bodies=[x for x in typed["indirectResults"] if x["name"]=="s40_echo_branch"]
    assert bodies==data["branchBodies"] and len(bodies)==1
    branch=bodies[0]
    assert branch["definition"] and branch["hasBody"] and branch["voidResult"] and branch["exclusiveResult"]
    assert (branch["pointerBytes"],branch["objectBytes"],branch["parameterCount"])==(8,24,2)
    assert branch["objectName"]==data["symbols"][-1]
    # Only retained actual disassembly/relocation, not a new readelf/objdump.
    assert "s40_echo_clobber" in (directory/"branch-machine.stdout").read_text()
    return {"directory":str(directory),"verifiedCases":5,"symbols":data["symbols"],
            "branchBodies":bodies,"actualActions":{x:data[x] for x in labels},
            "actualPositiveTarget":42,"actualWrongContractTarget":2,"imageBytes":exe.stat().st_size,
            "independentHostedLinkerTestOnly":True}

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument("--receipts",type=Path,required=True);a.add_argument("--ledger-module",type=Path,required=True)
    a.add_argument("--interop",type=Path,required=True);a.add_argument("--out",type=Path,required=True)
    args=a.parse_args();root=args.receipts.resolve(strict=True)
    evidence=Evidence(root,load_ledger(args.ledger_module.resolve(strict=True)))
    graphs=[];results=[]
    for case in CASES:
        graph,result=task(evidence,*case);graphs.append(graph);results.append(result)
    assert graphs[0]==graphs[1]
    independent=interop(args.interop.resolve(strict=True),results[0])
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.result-echo-presentation.v1","semanticReceipts":str(root),
            "retainedTasks":results,"retainedIndependentInterop":independent,
            "freshCompilerActions":0,"freshDiscoveryActions":0,"freshQueryActions":0,"freshTargetActions":0,
            "currentProof":False,"fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
