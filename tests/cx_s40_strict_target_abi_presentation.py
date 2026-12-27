#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Present the same actual scoped target ABI join receipts, without replay."""
import argparse
import json
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger, inspect

COUNTS={"definitions":5,"parameters":7,"returns":9,"calls":8,"registerArguments":12,
        "alignedCalls":8,"preservedFrames":5,"hiddenResultEchoes":3,"symbolIdentities":5,"decodedIdentities":5}
CASES=(("observe-positive","consumer.cpp",True),
       ("observe-unguarded","unguarded-caller.cpp",False))

def target_abi(program,positive):
    join=program["normalProgramTargetAbi"]
    entry=program["normalProgramEntryAbi"]
    selected=program["selectedCallerAbi"]
    physical=program["physicalCallerAbi"]
    assert join["observed"] is positive
    assert join["failure"]==(None if positive else "no-target-abi")
    assert join["caller"]==(4 if positive else None)
    assert join["finalAdmission"] is False and join["outsideScopeGeneralAbiPending"] is True
    assert entry["generalAbiPending"] is (not positive)
    assert entry["outsideScopeGeneralAbiPending"] is True and entry["finalAdmission"] is False
    assert {k:join[k] for k in COUNTS}=={k:v if positive else 0 for k,v in COUNTS.items()}
    if not positive:
        assert join["rows"]==[]
        return join
    assert entry["observed"] is selected["observed"] is physical["observed"] is True
    assert selected["caller"]==join["caller"]
    assert entry["definitions"]==join["definitions"]
    assert entry["parameters"]==join["parameters"] and entry["returns"]==join["returns"]
    assert entry["hiddenResultEchoObserved"]==join["hiddenResultEchoes"] and entry["hiddenResultEchoUnproved"]==0
    assert selected["registerArguments"]==physical["registerArguments"]==join["registerArguments"]
    assert selected["stackBytes"]==physical["stackArguments"]==0
    assert program["normalProviderMachine"]["destinationEchoes"]==join["hiddenResultEchoes"]
    assert program["normalProviderLayoutElf"]["observed"] and program["normalProviderLayoutElf"]["imageReused"]
    # Check actual projected row identities, not a second ABI proof:
    # CXC already reconciled same live typed source/MIR/placed/decoded facts.
    entries={r["symbol"]:r for r in entry["rows"]}
    slots={r["slot"]:r for r in physical["slots"]}
    assert len(entries)==5 and len(slots)==4
    assert [entries[i]["frameBytes"] for i in (1,2,3,4,5)]==[16,16,16,96,0]
    assert len(join["rows"])==len(selected["rows"])==8
    for r,s in zip(join["rows"],selected["rows"]):
        for key in ("call","callee","signature","slot","mirInstruction","argumentMask","stackBytes","provider"):
            assert r[key]==s[key]
        target=entries[r["callee"]]
        assert r["signature"]==target["signature"]
        assert r["placedSymbol"]==target["placedSymbol"] and r["decodedSymbol"]==target["decodedSymbol"]
        assert r["offset"]==slots[r["slot"]]["providerCallOffset" if r["provider"] else "tagCallOffset"]
        assert r["stackAligned"] is True and r["stackBytes"]==0 and r["physicalReturnRegister"]==0
        if r["provider"]:
            assert s["returnType"]==s["returnParts"]==0 and s["returnRegister"]==255
            assert target["hiddenResultEcho"] is True
        else:
            assert s["returnRegister"]==0 and target["hiddenResultEcho"] is False
    return join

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
    assert [x["state"] for x in obligations]==(["observed" if positive else "not-run"]*9+["pending"])
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==5
    assert graph["scope"]==proof["scope"] and tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*9+["pending"]
    assert graph["rules"][8]["prerequisites"]==[IDS[2],IDS[3],IDS[5],IDS[6]]
    join=target_abi(program,positive)
    if positive:
        assert program["siteObservations"][1]["scopedClosedLifetime"]["observed"] is True
        assert program["siteObservations"][1]["scopedClosedLifetime"]["caller"]==join["caller"]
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
    return receipt,{"label":label,"elapsedNs":row["elapsedNs"],"taskExitCode":3,"proofStatus":proof["status"],
                    "rawProgram":str(p),"objectBytes":obj.stat().st_size,"targetAbi":join,
                    "entryGeneralAbiPending":program["normalProgramEntryAbi"]["generalAbiPending"],
                    "obligations":obligations,"registryRevision":5,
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
    assert view["historicalReady"]==[IDS[9]] and view["recordedCandidate"]["id"]==IDS[9]
    assert view["blocked"]==[]
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.target-abi-presentation.v1","semanticReceipts":str(root),
            "retainedTasks":results,"retainedViews":[view],"freshCompilerActions":0,
            "freshDiscoveryActions":0,"freshQueryActions":0,"freshTargetActions":0,
            "currentProof":False,"fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
