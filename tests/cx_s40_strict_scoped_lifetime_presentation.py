#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only presentation of the actual same-Program scoped lifetime joint."""
import argparse
import json
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger, inspect
from cx_s40_strict_provider_layout_elf_presentation import no_unwind
from cx_s40_strict_entry_abi_active_init_presentation import active

CASES=(("observe-positive","consumer.cpp",True),
       ("observe-unguarded","unguarded-caller.cpp",False))

def joint(row,expected):
    assert row["observed"] is expected
    assert row["failure"]==(None if expected else "no-scoped-lifetime")
    assert row["caller"]==(4 if expected else None)
    assert row["generalReachableExceptionPending"] is True and row["finalAdmission"] is False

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
    assert [x["state"] for x in obligations]==(["observed" if positive else "not-run"]*8+["pending"]*2)
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==4
    assert graph["scope"]==proof["scope"] and tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*8+["pending"]*2
    assert graph["rules"][7]["prerequisites"]==[IDS[0],IDS[4]]
    units=program["siteObservations"];assert [r["unit"] for r in units]==[0,1]
    for idx,u in enumerate(units):
        expected=positive and idx==1
        no_unwind(u["closedNoUnwind"],expected)
        active(u["activeInitializationOwnership"],expected)
        joint(u["scopedClosedLifetime"],expected)
    assert program["normalProviderLayoutElf"]["observed"] is positive
    # The scoped joint is not a second generic initialization or EH
    # analyzer; keep generic unsupported evidence visible as emitted.
    generic=[{"symbol":f["symbol"],"status":f["localInitialization"]["status"],
              "advisory":f["localInitialization"]["advisory"]} for f in program["functions"]]
    assert generic and all(x["status"]=="unsupported" and x["advisory"] is True for x in generic)
    if positive:
        assert [x["symbol"] for x in generic]==[1,2,3,4,5]
        effect=units[1]["normalCallEffectReconciliation"]
        assert effect["observed"] is True
        assert (effect["localMayUnwind"],effect["projectedNoUnwind"],effect["unknownDeclarations"])==(4,8,8)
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
    return receipt,{"label":label,"taskExitCode":3,"proofStatus":proof["status"],"elapsedNs":row["elapsedNs"],
                    "rawProgram":str(p),"objectBytes":obj.stat().st_size,"registryRevision":4,
                    "units":[{k:u[k] for k in ("unit","closedNoUnwind","activeInitializationOwnership","scopedClosedLifetime","normalCallEffectReconciliation")} for u in units],
                    "genericLocalInitialization":generic,"obligations":obligations,
                    "retainedCompileActions":1,"retainedDiscoveryActions":2}

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument("--receipts",type=Path,required=True);a.add_argument("--ledger-module",type=Path,required=True)
    a.add_argument("--out",type=Path,required=True);args=a.parse_args()
    root=args.receipts.resolve(strict=True);evidence=Evidence(root,load_ledger(args.ledger_module.resolve(strict=True)))
    receipts=[];results=[]
    for case in CASES:
        receipt,result=task(evidence,*case);receipts.append(receipt);results.append(result)
    assert receipts[0]["formalProof"]["ruleGraph"]==receipts[1]["formalProof"]["ruleGraph"]
    view=inspect(evidence,"inspect-positive-next",receipts[0])
    assert view["historicalReady"]==[IDS[8]] and view["recordedCandidate"]["id"]==IDS[8]
    assert view["blocked"]==[{"id":IDS[9],"blockedBy":[IDS[8]]}]
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.scoped-lifetime-presentation.v1","semanticReceipts":str(root),
            "retainedTasks":results,"retainedViews":[view],"freshCompilerActions":0,
            "freshDiscoveryActions":0,"freshQueryActions":0,"currentProof":False,"fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
