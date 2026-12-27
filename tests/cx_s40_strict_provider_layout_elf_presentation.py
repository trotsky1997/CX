#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Project the same actual retained ordinal6 and scoped no-unwind receipts."""
import argparse
import json
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger, inspect
from cx_s40_strict_provider_layout_source_presentation import check_layout

CASES=(("observe-positive","provider.cpp","consumer.cpp","observed",None,4600),
       ("observe-layout-wrong-order","wrong-layout-order.cpp","consumer.cpp","refused","layout-query-order",4616),
       ("observe-layout-duplicate","duplicate-layout-object.cpp","consumer.cpp","refused","duplicate-provider-layout-source",4696),
       ("observe-unguarded","provider.cpp","unguarded-caller.cpp","not-applicable","no-provider-layout-source",4264))
PHYSICAL_COUNTS={"placedItems":6,"placedBytes":48,"placedAlignment":16,
                 "decodedItems":6,"decodedBytes":48,"decodedAlignment":16,
                 "roundtrips":1,"elfBytes":4600,"groupChecks":2,"decodedFunctions":5}
UNWIND_COUNTS={"definitions":5,"placedLowirInstructions":106,"directCalls":8,
               "providerDestructorChecks":11,"callerDestructorChecks":12}

def physical(row,positive,reason):
    assert row["sealed"] is row["observed"] is row["imageReused"] is positive
    assert row["finalAdmission"] is False
    assert row["sealFailure"]==row["failure"]==reason
    symbols=[row[x] for x in ("sourceSymbol","placedObjectSymbol","decodedObjectSymbol")]
    assert symbols==([0,6,11] if positive else [None]*3)
    assert {k:row[k] for k in PHYSICAL_COUNTS}=={k:v if positive else 0 for k,v in PHYSICAL_COUNTS.items()}

def no_unwind(row,expected):
    assert row["scopedNoUnwindObserved"] is expected
    assert row["failure"]==(None if expected else "no-closed-program")
    assert row["initializationLifetimePending"] is True and row["finalAdmission"] is False
    assert {k:row[k] for k in UNWIND_COUNTS}=={k:v if expected else 0 for k,v in UNWIND_COUNTS.items()}

def task(evidence,label,provider_name,caller_name,status,reason,object_bytes):
    positive=status=="observed";no_plan=status=="not-applicable";refused=status=="refused"
    task_status,rc=("refused",1) if refused else ("pending",3)
    row,origin=evidence.actual(label);assert row["rc"]==rc
    directory=origin/(label+"-task");receipt=one_json(directory/"receipt.json")
    assert receipt["schema"]=="cx.strict.task.v2" and receipt["operation"]=="observe"
    assert receipt["status"]==task_status and receipt["exitCode"]==rc
    assert receipt["directory"]==str(directory)
    assert receipt["compilerExit"]==0 and receipt["compilerActions"]==1 and receipt["discoveryActions"]==2
    assert receipt["programComplete"] is receipt["fullStrict"] is receipt["scopedStrictAccepted"] is receipt["finalAdmission"] is False
    program_path=Path(receipt["raw"]["program"]).resolve(strict=True)
    object_path=Path(receipt["raw"]["object"]).resolve(strict=True)
    assert program_path==directory/"program.json" and object_path==directory/"program.o"
    assert object_path.stat().st_size==object_bytes
    program=one_json(program_path);assert program["schema"]=="cxc.lowir-program-facts.v1" and program["complete"] is False
    assert program["sources"]==receipt["sources"]
    assert [Path(s).name for s in receipt["sources"]]==[provider_name,caller_name]
    proof=program["formalProof"];assert receipt["formalProof"]==proof
    assert proof["schema"]=="cxc.native-formal-observation.v1" and proof["scope"]=="native.expected.normal-caller.v1"
    assert proof["status"]==status and proof["finalAdmission"] is False
    obligations=proof["obligations"]
    assert tuple(x["id"] for x in obligations)==IDS
    states=["not-run"]*7 if no_plan else ["observed"]*6+["refused" if refused else "observed"]
    assert [x["state"] for x in obligations]==states+["pending"]*3
    assert obligations[6]["reason"]==("prior-obligation" if no_plan else reason)
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==3
    assert graph["scope"]==proof["scope"] and tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*7+["pending"]*3
    assert graph["rules"][6]["prerequisites"]==[IDS[5]]
    assert program["normalProviderMachine"]["observed"] is (not no_plan)
    layout=program["normalProviderLayoutElf"];physical(layout,positive,reason)
    if positive:assert layout["elfBytes"]==object_bytes
    units=program["siteObservations"];assert [r["unit"] for r in units]==[0,1]
    provider,consumer=[r["providerLayoutSource"] for r in units]
    check_layout(provider,reason if refused else None)
    check_layout(consumer,"no-provider-layout-source")
    no_unwind(units[0]["closedNoUnwind"],False)
    no_unwind(units[1]["closedNoUnwind"],not no_plan)
    # The source/preopt stage's placedElfPending is explicitly stage-local.
    # Independently authoritative top-level placed/decoded evidence is above.
    # Never relabel the no-unwind sub-observation as ordinal7 observed.
    stdout=(origin/(label+".stdout")).read_text()
    if "--json" in row["argv"]:assert json.loads(stdout)==receipt
    else:
        lines=stdout.splitlines()
        assert f"strict: {task_status} (exit {rc})" in lines
        assert "operation: observe" in lines and "fullStrict=false" in lines
        assert "scopedStrictAccepted=false" in lines and "finalAdmission=false" in lines
        assert "scope: "+proof["scope"] in lines and "evidence: "+receipt["directory"] in lines
        for item in obligations:
            line=f'obligation: {item["id"]} {item["state"]}'
            if item["reason"]:line+=" "+item["reason"]
            assert line in lines
    return receipt,{"label":label,"taskExitCode":rc,"compilerExit":0,"proofStatus":status,
                     "elapsedNs":row["elapsedNs"],"rawProgram":str(program_path),
                     "rawObject":str(object_path),"objectBytes":object_bytes,"physical":layout,
                     "providerSource":provider,"consumerSource":consumer,
                     "providerNoUnwind":units[0]["closedNoUnwind"],
                     "callerNoUnwind":units[1]["closedNoUnwind"],"obligations":obligations,
                     "retainedCompileActions":1,"retainedDiscoveryActions":2,"registryRevision":3}

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument("--receipts",type=Path,required=True)
    a.add_argument("--ledger-module",type=Path,required=True)
    a.add_argument("--out",type=Path,required=True)
    args=a.parse_args();root=args.receipts.resolve(strict=True)
    evidence=Evidence(root,load_ledger(args.ledger_module.resolve(strict=True)))
    results=[];receipts=[]
    for case in CASES:
        receipt,result=task(evidence,*case);receipts.append(receipt);results.append(result)
    assert all(r["formalProof"]["ruleGraph"]==receipts[0]["formalProof"]["ruleGraph"] for r in receipts)
    view=inspect(evidence,"inspect-positive-next",receipts[0])
    assert view["historicalReady"]==[IDS[7],IDS[8]]
    assert view["recordedCandidate"]["id"]==IDS[7]
    assert view["blocked"]==[{"id":IDS[9],"blockedBy":[IDS[7],IDS[8]]}]
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.provider-layout-elf-presentation.v1","semanticReceipts":str(root),
            "retainedTasks":results,"retainedViews":[view],"freshCompilerActions":0,
            "freshDiscoveryActions":0,"freshQueryActions":0,"currentProof":False,
            "fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
