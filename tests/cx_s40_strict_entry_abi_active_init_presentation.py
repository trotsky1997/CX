#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Project retained entry-ABI/active-initialization evidence; no subprocess."""
import argparse
import json
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger

ABI={"attempts":5,"definitions":5,"parameters":7,"returns":9,"directCalls":8,
     "mirInstructions":77,"placedDecoded":5,"hiddenResultEchoUnproved":3}
ACTIVE={"graphNodes":71,"graphEdges":76,"owners":4,"initializedRegions":10,
        "tagReads":4,"guardEdges":4,"payloadReads":6,"normalReturns":5,"returnLiveOwners":14}
CASES=(("observe-positive","consumer.cpp",True),("observe-unguarded","unguarded-caller.cpp",False))

def active(row,expected):
    assert row["scopedActiveInitObserved"] is expected
    assert row["failure"]==(None if expected else "no-active-init")
    assert row["exceptionalLifetimePending"] is True and row["finalAdmission"] is False
    assert {k:row[k] for k in ACTIVE}=={k:v if expected else 0 for k,v in ACTIVE.items()}

def abi(row,expected):
    assert row["observed"] is expected
    assert row["generalAbiPending"] is True and row["finalAdmission"] is False
    if expected:
        assert row["failure"] is None
        assert {k:row[k] for k in ABI}==ABI
        rows=row["rows"]
        assert [r["role"] for r in rows]==["provider"]*3+["caller","tag"]
        assert [r["symbol"] for r in rows]==[1,2,3,4,5]
        assert [r["signature"] for r in rows]==[0,1,2,3,4]
        assert [r["placedSymbol"] for r in rows]==[1,2,3,4,5]
        assert [r["decodedSymbol"] for r in rows]==[6,7,8,9,10]
        assert all(r["observed"] and r["failure"] is None for r in rows)
        for r in rows[:3]:
            assert len(r["parameters"])==2
            result,value=r["parameters"]
            assert result=={"type":13,"width":8,"reg":7,"pass":1,"alias":2,"objectBytes":24,"stack":0}
            assert value=={"type":8,"width":8,"reg":6,"pass":0,"alias":0,"objectBytes":0,"stack":0}
            assert r["returnType"]==r["returnParts"]==0 and r["returnRegister"]==255
            assert r["returns"]==1 and r["directCalls"]==0
        caller,tag=rows[3:]
        assert caller["parameters"]==[] and caller["returnRegister"]==0 and caller["returnParts"]==1
        assert caller["frameBytes"]==96 and caller["returns"]==5 and caller["directCalls"]==8
        assert len(tag["parameters"])==1 and tag["returnRegister"]==0 and tag["returnParts"]==1
        assert tag["returns"]==1 and tag["directCalls"]==0
        assert sum(len(r["parameters"]) for r in rows)==row["parameters"]
        for k in ("returns","directCalls","mirInstructions"):assert sum(r[k] for r in rows)==row[k]
        assert [(r["section"],r["offset"],r["size"]) for r in rows]==[(1,0,17),(1,32,17),(1,64,13),(1,80,212),(2,0,10)]
    else:
        assert row["failure"]=="no-entry-abi"
        assert all(row[k]==0 for k in ABI) and row["rows"]==[]

def task(evidence,label,caller_name,positive):
    row,origin=evidence.actual(label);assert row["rc"]==3
    directory=origin/(label+"-task");receipt=one_json(directory/"receipt.json")
    assert receipt["schema"]=="cx.strict.task.v2" and receipt["operation"]=="observe"
    assert receipt["status"]=="pending" and receipt["exitCode"]==3
    assert receipt["directory"]==str(directory)
    assert receipt["compilerExit"]==0 and receipt["compilerActions"]==1 and receipt["discoveryActions"]==2
    assert receipt["programComplete"] is receipt["fullStrict"] is receipt["scopedStrictAccepted"] is receipt["finalAdmission"] is False
    p=Path(receipt["raw"]["program"]).resolve(strict=True);obj=Path(receipt["raw"]["object"]).resolve(strict=True)
    assert p==directory/"program.json" and obj==directory/"program.o"
    program=one_json(p);assert program["schema"]=="cxc.lowir-program-facts.v1" and program["complete"] is False
    assert program["sources"]==receipt["sources"]
    assert [Path(s).name for s in receipt["sources"]]==["provider.cpp",caller_name]
    proof=program["formalProof"];assert receipt["formalProof"]==proof
    assert proof["schema"]=="cxc.native-formal-observation.v1" and proof["scope"]=="native.expected.normal-caller.v1"
    assert proof["status"]==("observed" if positive else "not-applicable") and proof["finalAdmission"] is False
    obligations=proof["obligations"]
    assert tuple(x["id"] for x in obligations)==IDS
    assert [x["state"] for x in obligations]==(["observed" if positive else "not-run"]*7+["pending"]*3)
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==3
    assert graph["scope"]==proof["scope"] and tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*7+["pending"]*3
    units=program["siteObservations"];assert [r["unit"] for r in units]==[0,1]
    active(units[0]["activeInitializationOwnership"],False)
    active(units[1]["activeInitializationOwnership"],positive)
    entry=program["normalProgramEntryAbi"];abi(entry,positive)
    assert program["normalProviderLayoutElf"]["observed"] is positive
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
    return graph,{"label":label,"elapsedNs":row["elapsedNs"],"taskExitCode":3,
                  "proofStatus":proof["status"],"rawProgram":str(p),"objectBytes":obj.stat().st_size,
                  "entryAbi":entry,"providerActiveInit":units[0]["activeInitializationOwnership"],
                  "callerActiveInit":units[1]["activeInitializationOwnership"],
                  "obligations":obligations,"registryRevision":3,
                  "retainedCompileActions":1,"retainedDiscoveryActions":2}

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument("--receipts",type=Path,required=True);a.add_argument("--ledger-module",type=Path,required=True)
    a.add_argument("--out",type=Path,required=True);args=a.parse_args()
    root=args.receipts.resolve(strict=True);evidence=Evidence(root,load_ledger(args.ledger_module.resolve(strict=True)))
    results=[];graphs=[]
    for case in CASES:
        graph,result=task(evidence,*case);graphs.append(graph);results.append(result)
    assert graphs[0]==graphs[1]
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.entry-abi-active-init-presentation.v1","semanticReceipts":str(root),
            "retainedTasks":results,"freshCompilerActions":0,"freshDiscoveryActions":0,"freshQueryActions":0,
            "currentProof":False,"fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
