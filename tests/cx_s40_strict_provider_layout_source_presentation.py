#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read only the actual retained source/preopt layout observations. No subprocess."""
import argparse
import json
import sys
from pathlib import Path

# Reuse the actual ActionLedger origin/physical-output and rule identity checks
# from the already accepted provider-machine presentation observer.
sys.dont_write_bytecode=True
from cx_s40_strict_provider_machine_presentation import Evidence, IDS, one_json, load_ledger

CASES=(("observe-positive","provider.cpp",None),
       ("observe-layout-wrong-order","wrong-layout-order.cpp","layout-query-order"),
       ("observe-layout-duplicate","duplicate-layout-object.cpp","duplicate-provider-layout-source"))
VALUES=[24,8,16,8,16,8]

def check_layout(layout,reason):
    assert layout["placedElfPending"] is True and layout["finalAdmission"] is False
    if reason is None:
        assert layout["sourceObserved"] is True and layout["preoptObserved"] is True
        assert layout["sourceFailure"] is None and layout["preoptFailure"] is None
        assert isinstance(layout["symbol"],int) and not isinstance(layout["symbol"],bool)
        assert layout["symbol"]>=0 and layout["line"]==4 and layout["column"]>0
        assert layout["queries"]==6 and layout["values"]==VALUES
        assert (layout["items"],layout["bytes"],layout["alignment"])==(6,48,16)
    else:
        assert layout["sourceObserved"] is False and layout["preoptObserved"] is False
        assert layout["sourceFailure"]==layout["preoptFailure"]==reason
        assert layout["symbol"] is None and layout["queries"]==0 and layout["values"]==[]
        assert (layout["items"],layout["bytes"],layout["alignment"])==(0,0,0)

def task(evidence,label,filename,reason):
    row,origin=evidence.actual(label)
    assert row["rc"]==3
    directory=origin/(label+"-task")
    receipt=one_json(directory/"receipt.json")
    assert receipt["schema"]=="cx.strict.task.v2" and receipt["operation"]=="observe"
    assert receipt["status"]=="pending" and receipt["exitCode"]==3
    assert receipt["directory"]==str(directory)
    assert receipt["compilerActions"]==1 and receipt["discoveryActions"]==2
    assert receipt["compilerExit"]==0 and receipt["programComplete"] is False
    assert receipt["fullStrict"] is receipt["finalAdmission"] is receipt["scopedStrictAccepted"] is False
    program_path=Path(receipt["raw"]["program"]).resolve(strict=True)
    assert program_path==directory/"program.json"
    program=one_json(program_path)
    assert program["schema"]=="cxc.lowir-program-facts.v1" and program["complete"] is False
    assert program["sources"]==receipt["sources"]
    assert [Path(s).name for s in receipt["sources"]]==[filename,"consumer.cpp"]
    rows=program["siteObservations"]
    assert len(rows)==2 and [r["unit"] for r in rows]==[0,1]
    provider,consumer=[r["providerLayoutSource"] for r in rows]
    check_layout(provider,reason)
    check_layout(consumer,"no-provider-layout-source")
    if reason is None:
        assert len(rows[0]["providers"])==3 and not rows[1]["providers"]
        assert provider["symbol"] not in [r["symbol"] for r in rows[0]["providers"]]
    proof=program["formalProof"]
    assert receipt["formalProof"]==proof
    assert proof["schema"]=="cxc.native-formal-observation.v1"
    assert proof["scope"]=="native.expected.normal-caller.v1" and proof["finalAdmission"] is False
    obligations=proof["obligations"]
    assert tuple(x["id"] for x in obligations)==IDS
    assert [x["state"] for x in obligations[6:]]==["pending"]*4
    assert obligations[6]["reason"]=="outside-bounded-observation"
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==2
    assert graph["scope"]==proof["scope"]
    assert tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*6+["pending"]*4
    assert graph["rules"][6]["prerequisites"]==[IDS[5]]
    if reason is None:
        assert proof["status"]=="observed" and [x["state"] for x in obligations[:6]]==["observed"]*6
        assert program["normalProviderMachine"]["observed"] is True
    # Negative source-layout rows are not ordinal6 formal refusals, because
    # this sub-observation explicitly leaves placed ELF and ordinal6 pending.
    # Do not infer the earlier caller/provider-machine scope from the filename.
    stdout=(origin/(label+".stdout")).read_text()
    if "--json" in row["argv"]:
        assert json.loads(stdout)==receipt
    else:
        lines=stdout.splitlines()
        assert "strict: pending (exit 3)" in lines and "operation: observe" in lines
        assert "fullStrict=false" in lines and "finalAdmission=false" in lines
        assert "scope: "+proof["scope"] in lines
        assert "evidence: "+receipt["directory"] in lines
        for item in obligations:
            line=f'obligation: {item["id"]} {item["state"]}'
            if item["reason"]:line+=" "+item["reason"]
            assert line in lines
    return graph,{"label":label,"taskExitCode":3,"proofStatus":proof["status"],
                  "elapsedNs":row["elapsedNs"],"rawProgram":str(program_path),
                  "provider":provider,"consumer":consumer,"obligations":obligations,
                  "normalProviderMachineObserved":program["normalProviderMachine"]["observed"],
                  "registryRevision":2,"retainedCompileActions":1,"retainedDiscoveryActions":2}

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument("--receipts",type=Path,required=True)
    a.add_argument("--ledger-module",type=Path,required=True)
    a.add_argument("--out",type=Path,required=True)
    args=a.parse_args();root=args.receipts.resolve(strict=True)
    evidence=Evidence(root,load_ledger(args.ledger_module.resolve(strict=True)))
    results=[];graphs=[]
    for case in CASES:
        graph,result=task(evidence,*case);graphs.append(graph);results.append(result)
    assert graphs[0]==graphs[1]==graphs[2]
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.provider-layout-source-presentation.v1",
            "semanticReceipts":str(root),"retainedTasks":results,
            "freshCompilerActions":0,"freshDiscoveryActions":0,"freshQueryActions":0,
            "currentProof":False,"fullStrict":False,"finalAdmission":False,
            "placedElfPending":True,"ordinal6":"pending"}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
