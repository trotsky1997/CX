#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only projection of actual ordinal5 proof receipts. No subprocess."""
import argparse
import importlib.util
import json
import sys
from pathlib import Path

IDS=("source-normal-handoff-effects","preopt-caller-abi","selected-caller-abi",
     "physical-caller-footprint","normal-scalar-control","same-program-provider-machine",
     "same-program-layout-elf","exceptional-control-lifetime","general-abi","final-strict-admission")
EXPECTED_COUNTS={"functions":3,"instructions":20,"bytes":47,"stores":8,"returns":3,
                 "destructorChecks":11,"callerRelocations":8,"definitions":5}

def one_json(path):
    data=json.loads(path.read_text())
    assert isinstance(data,dict)
    return data

def load_ledger(path):
    sys.dont_write_bytecode=True
    spec=importlib.util.spec_from_file_location("native_formal_action_receipt",path)
    assert spec and spec.loader
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    return module

class Evidence:
    def __init__(self,root,module):
        self.root=root;self.module=module
        ledger=one_json(root/"formal-actions.json")
        assert ledger["schema"]=="cxc.formal-action-receipts/1" and ledger["directory"]==str(root)
        self.actions=ledger["actions"]
        self.prior=Path(ledger["resumeFrom"]).resolve(strict=True) if ledger["resumeFrom"] else None
        self.previous={}
        if self.prior:
            prior=one_json(self.prior/"formal-actions.json")
            assert prior["schema"]==ledger["schema"] and prior["directory"]==str(self.prior)
            self.previous=prior["actions"]
    def actual(self,label):
        row=self.actions[label]
        origin=Path(row["rawOrigin"]).resolve(strict=True)
        assert origin in (self.root,self.prior)
        assert row["rc"]==row["expectedRc"] and row["status"] in ("observed","pending","expected-refusal")
        if origin!=self.root:
            prior=self.previous[label]
            assert row["retainedFrom"]==str(self.prior)
            for key in ("argv","rc","rawOrigin","inputs","outputs"):assert row[key]==prior[key]
        assert self.module.same_files(row["outputs"]),label
        return row,origin

def actual_task(evidence,label,kind):
    row,origin=evidence.actual(label)
    task=origin/(label+"-task");receipt=one_json(task/"receipt.json")
    assert receipt["schema"]=="cx.strict.task.v2" and receipt["operation"]=="observe"
    assert receipt["directory"]==str(task)
    assert receipt["compilerActions"]==1 and receipt["discoveryActions"]==2
    assert receipt["fullStrict"] is False and receipt["finalAdmission"] is False and receipt["scopedStrictAccepted"] is False
    assert receipt["compilerExit"]==0 and receipt["programComplete"] is False
    expected_status,expected_rc=("refused",1) if kind=="refusal" else ("pending",3)
    assert (receipt["status"],receipt["exitCode"],row["rc"])==(expected_status,expected_rc,expected_rc)
    program_path=Path(receipt["raw"]["program"]).resolve(strict=True)
    assert program_path==task/"program.json"
    program=one_json(program_path)
    assert program["schema"]=="cxc.lowir-program-facts.v1" and program["complete"] is False
    proof=program["formalProof"];assert receipt["formalProof"]==proof
    assert proof["schema"]=="cxc.native-formal-observation.v1"
    assert proof["scope"]=="native.expected.normal-caller.v1" and proof["finalAdmission"] is False
    obligations=proof["obligations"]
    assert tuple(x["id"] for x in obligations)==IDS
    graph=proof["ruleGraph"]
    assert graph["schema"]=="cxc.native-formal-rule-graph.v2" and graph["registryRevision"]==2
    assert graph["scope"]==proof["scope"]
    assert tuple(x["id"] for x in graph["rules"])==IDS
    assert [x["implementation"] for x in graph["rules"]]==["active"]*6+["pending"]*4
    machine=program["normalProviderMachine"]
    assert machine["layoutElfPending"] is True and machine["finalAdmission"] is False
    if kind=="positive":
        assert proof["status"]=="observed"
        assert [x["state"] for x in obligations]==["observed"]*6+["pending"]*4
        assert machine["sealed"] is True and machine["observed"] is True
        assert machine["sealFailure"] is None and machine["failure"] is None
        assert {key:machine[key] for key in EXPECTED_COUNTS}==EXPECTED_COUNTS
    elif kind=="no-plan":
        assert proof["status"]=="not-applicable"
        assert [x["state"] for x in obligations]==["not-run"]*6+["pending"]*4
        assert machine["observed"] is False and machine["sealed"] is False
        assert machine["providers"]==[]
        assert all(machine[key]==0 for key in EXPECTED_COUNTS)
    else:
        assert proof["status"]=="refused"
        assert [x["state"] for x in obligations]==["observed"]*5+["refused"]+["pending"]*4
        assert isinstance(obligations[5]["reason"],str) and obligations[5]["reason"]
        assert machine["observed"] is False
        assert obligations[5]["reason"] in (machine["sealFailure"],machine["failure"])
    args=row["argv"];stdout=(origin/(label+".stdout")).read_text()
    if "--json" in args:assert json.loads(stdout)==receipt
    else:
        assert f'strict: {receipt["status"]} (exit {receipt["exitCode"]})' in stdout.splitlines()
        lines=stdout.splitlines()
        assert "fullStrict=false" in lines and "finalAdmission=false" in lines
        for item in obligations:
            line=f'obligation: {item["id"]} {item["state"]}'
            if item["reason"]:line+=" "+item["reason"]
            assert line in lines,(label,line)
    return receipt,{"label":label,"status":proof["status"],"taskExitCode":row["rc"],
                    "retainedCompileActions":1,"retainedDiscoveryActions":receipt["discoveryActions"],
                    "providerMachine":machine,"obligations":obligations,"ruleRegistryRevision":2}

def check_frontier(proof,frontier):
    # Direct graph metadata only; not computation of proof or fresh admission.
    obligations=proof["obligations"];graph=proof["ruleGraph"]
    assert frontier["recordedCandidate"]==next((x for x in obligations if x["state"]!="observed"),None)
    assert frontier["refused"]==[x["id"] for x in obligations if x["state"]=="refused"]
    if proof["status"]=="not-applicable":
        assert frontier["status"]=="scope-not-selected" and not frontier["ready"] and not frontier["blocked"]
        return
    states={x["id"]:x["state"] for x in obligations}
    ready=[];blocked=[]
    for rule in graph["rules"]:
        id=rule["id"]
        if states[id] in ("observed","refused"):continue
        unmet=[prior for prior in rule["prerequisites"] if states[prior]!="observed"]
        if unmet:blocked.append({"id":id,"blockedBy":unmet})
        elif states[id]=="pending":ready.append(id)
    assert frontier["ready"]==ready and frontier["blocked"]==blocked
    assert frontier["status"]==("ready" if ready else "blocked")

def inspect(evidence,label,receipt):
    row,origin=evidence.actual(label)
    assert row["rc"]==3
    stdout=origin/(label+".stdout")
    if "--next" in row["argv"]:
        assert "--json" not in row["argv"]
        lines=stdout.read_text().splitlines()
        assert lines[:9]==["strict inspect: historical evidence (not a current check)",
                          "view status: historical (exit 3)","historical=true",
                          "currentProof=false","fullStrict=false","finalAdmission=false",
                          "compilerActions=0","discoveryActions=0","targetActions=0"]
        assert "receipt: "+str(Path(receipt["directory"])/"receipt.json") in lines
        assert "recorded schema: "+receipt["schema"] in lines
        assert "recorded operation: "+receipt["operation"] in lines
        assert f'recorded status: {receipt["status"]} (exit {receipt["exitCode"]})' in lines
        assert "compiler: "+receipt["compiler"] in lines
        assert "evidence: "+receipt["directory"] in lines
        assert "scopedStrictAcceptedHistorical=false" in lines
        assert "scope: "+receipt["formalProof"]["scope"] in lines
        assert [x[8:] for x in lines if x.startswith("source: ")]==receipt["sources"]
        for key,value in receipt["raw"].items():
            assert f"recorded raw {key}: {value}" in lines
        expected=[]
        for item in receipt["formalProof"]["obligations"]:
            line=f'obligation: {item["id"]} {item["state"]}'
            if item["reason"]:line+=" "+item["reason"]
            expected.append(line)
        assert [x for x in lines if x.startswith("obligation: ")]==expected
        def single(prefix,default=None):
            values=[x[len(prefix):] for x in lines if x.startswith(prefix)]
            assert len(values)<=1,prefix
            return values[0] if values else default
        frontier={"status":single("frontier: "),"detail":single("frontier detail: "),
                  "recordedCandidate":json.loads(single("recorded candidate: ","null")),
                  "ready":[x[len("ready pending: "):] for x in lines if x.startswith("ready pending: ")],
                  "refused":[x[len("refused: "):] for x in lines if x.startswith("refused: ")],
                  "blocked":json.loads(single("blocked: ","[]"))}
        assert frontier["detail"]
        check_frontier(receipt["formalProof"],frontier)
        return {"label":label,"view":"inspect-next-text","historicalReady":frontier["ready"],
                "recordedCandidate":frontier["recordedCandidate"],"blocked":frontier["blocked"],"retained":True}
    doc=one_json(stdout)
    assert doc["schema"]=="cx.strict.view.v2" and doc["view"]=="inspect" and doc["status"]=="historical" and doc["exitCode"]==3
    assert doc["historical"] is True and doc["currentProof"] is doc["fullStrict"] is doc["finalAdmission"] is False
    assert doc["compilerActions"]==doc["discoveryActions"]==doc["targetActions"]==0
    assert doc["receipt"]["formalProof"]==receipt["formalProof"] and doc["graphAvailable"] is True
    assert doc["receipt"]["schema"]==receipt["schema"] and doc["receipt"]["exitCode"]==receipt["exitCode"]
    check_frontier(receipt["formalProof"],doc["frontier"])
    return {"label":label,"view":"inspect","historicalReady":doc["frontier"]["ready"],"retained":True}

def rules(evidence,label,receipt):
    row,origin=evidence.actual(label);assert row["rc"]==3
    doc=one_json(origin/(label+".stdout"))
    assert doc["schema"]=="cx.strict.view.v2" and doc["view"]=="rules" and doc["status"]=="historical" and doc["exitCode"]==3
    assert doc["historical"] is True and doc["currentProof"] is doc["fullStrict"] is doc["finalAdmission"] is False
    assert doc["compilerActions"]==doc["discoveryActions"]==doc["targetActions"]==0
    assert doc["graphAvailable"] is True and doc["ruleGraph"]==receipt["formalProof"]["ruleGraph"]
    return {"label":label,"view":"rules","revision":doc["ruleGraph"]["registryRevision"],"retained":True}

def compare(evidence,label):
    row,origin=evidence.actual(label);assert row["rc"]==2
    doc=one_json(origin/(label+".stdout"))
    assert doc["schema"]=="cx.strict.view.v2" and doc["view"]=="compare" and doc["status"]=="incomparable" and doc["exitCode"]==2
    assert doc["historical"] is True and doc["currentProof"] is doc["fullStrict"] is doc["finalAdmission"] is False
    assert doc["compilerActions"]==doc["discoveryActions"]==doc["targetActions"]==0
    assert doc["comparable"] is False and doc["transitions"]==[] and doc["comparisonReason"]
    revisions={doc[key]["formalProof"]["ruleGraph"]["registryRevision"] for key in ("previous","current")}
    assert revisions=={1,2}
    return {"label":label,"view":"compare","revisions":[1,2],"comparable":False,"retained":True}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--receipts",type=Path,required=True);p.add_argument("--ledger-module",type=Path,required=True)
    p.add_argument("--positive",required=True);p.add_argument("--no-plan",required=True)
    p.add_argument("--refusal")
    p.add_argument("--inspect-positive");p.add_argument("--inspect-no-plan");p.add_argument("--inspect-refusal")
    p.add_argument("--rules-positive");p.add_argument("--compare-revisions")
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    root=a.receipts.resolve(strict=True)
    evidence=Evidence(root,load_ledger(a.ledger_module.resolve(strict=True)))
    positive,pos=actual_task(evidence,a.positive,"positive")
    no_plan,no=actual_task(evidence,a.no_plan,"no-plan")
    assert positive["formalProof"]["ruleGraph"]==no_plan["formalProof"]["ruleGraph"]
    tasks=[pos,no];views=[]
    refused=None
    if a.refusal:
        refused,ref=actual_task(evidence,a.refusal,"refusal")
        assert refused["formalProof"]["ruleGraph"]==positive["formalProof"]["ruleGraph"]
        tasks.append(ref)
    for label,receipt in ((a.inspect_positive,positive),(a.inspect_no_plan,no_plan),(a.inspect_refusal,refused)):
        if label:
            assert receipt is not None
            views.append(inspect(evidence,label,receipt))
    if a.rules_positive:views.append(rules(evidence,a.rules_positive,positive))
    if a.compare_revisions:views.append(compare(evidence,a.compare_revisions))
    # Optional scope is named explicitly rather than pretending a view/task
    # absent from the actual producer gate ran.
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    result={"schema":"cx.strict.provider-machine-presentation.v1",
            "semanticReceipts":str(root),"retainedTasks":tasks,"retainedViews":views,
            "refusalObserved":bool(a.refusal),"historicalViewsObserved":len(views),
            "freshCompilerActions":0,"freshDiscoveryActions":0,"freshQueryActions":0,
            "currentProof":False,"fullStrict":False,"finalAdmission":False}
    (out/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
