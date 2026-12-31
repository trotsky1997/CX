#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""V2 actual CX Strict presentation; same semantic/query raw, one fresh help."""
import argparse
import importlib.util
import json
import re
import shutil
import sys
from pathlib import Path

FRESH={
    "observe-positive":("observe","pending",3,False),
    "observe-unguarded":("observe","pending",3,True),
    "check-safe":("check","verified-scoped",0,False),
    "check-refused":("check","refused",1,False),
    "check-pending":("check","pending",3,True),
}
VIEWS={
    "inspect-v1":("inspect","historical",3,True),
    "inspect-v1-next":("inspect","historical",3,False),
    "inspect-v1-safe":("inspect","historical",3,True),
    "rules-v1":("rules","historical",3,True),
    "inspect-v2":("inspect","historical",3,True),
    "inspect-v2-next":("inspect","historical",3,False),
    "inspect-v2-no-plan":("inspect","historical",3,True),
    "rules-v2":("rules","historical",3,True),
    "compare-v2-self":("compare","historical",3,True),
    "compare-v2-sources":("compare","incomparable",2,True),
    "compare-v2-scope":("compare","incomparable",2,True),
    "compare-v1-v2":("compare","incomparable",2,True),
    "compare-mutated-flags":("compare","incomparable",2,True),
    "inspect-v1-copy":("inspect","historical",3,True),
    "inspect-invalid-json":("inspect","invalid",2,True),
    "inspect-invalid-path":("inspect","invalid",2,True),
    "inspect-invalid-provenance":("inspect","invalid",2,True),
}
IDS=("source-normal-handoff-effects","preopt-caller-abi","selected-caller-abi",
     "physical-caller-footprint","normal-scalar-control","same-program-provider-machine",
     "same-program-layout-elf","exceptional-control-lifetime","general-abi","final-strict-admission")

def one_json(text):
    doc=json.loads(text);assert isinstance(doc,dict);return doc

def read_json(path):
    return one_json(path.read_text())

def bit(value):
    assert type(value) is bool
    return str(value).lower()

def load_ledger(path):
    sys.dont_write_bytecode=True
    spec=importlib.util.spec_from_file_location("native_formal_action_receipt",path)
    assert spec and spec.loader
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module

def fresh_text(text,doc):
    lines=text.splitlines()
    expected=[
        f'strict: {doc["status"]} (exit {doc["exitCode"]})',
        f'operation: {doc["operation"]}',f'compiler: {doc["compiler"]}',
        *[f"source: {source}" for source in doc["sources"]],
        f'evidence: {doc["directory"]}',"fullStrict=false",
        f'scopedStrictAccepted={bit(doc["scopedStrictAccepted"])}',"finalAdmission=false",
    ]
    if "reason" in doc:expected.append("reason: "+doc["reason"])
    proof=doc.get("formalProof")
    if proof:
        expected.append("scope: "+proof["scope"])
        for row in proof["obligations"]:
            expected.append("obligation: "+row["id"]+" "+row["state"]+
                            (" "+row["reason"] if row["reason"] else ""))
    expected.extend("diagnostic: "+(item.get("code") or item["stage"])+" "+item["message"]
                    for item in doc["diagnostics"])
    assert lines==expected,(lines,expected)

def fresh_view(root,label,args,row,compiler):
    operation,status,rc,machine=FRESH[label]
    assert args[:2]==["strict",operation] and ("--json" in args)==machine
    assert row["rc"]==rc
    task=root/(label+"-task");doc=read_json(task/"receipt.json")
    assert (doc["schema"],doc["operation"],doc["status"],doc["exitCode"])==("cx.strict.task.v2",operation,status,rc)
    assert doc["compiler"]==str(compiler) and doc["directory"]==str(task)
    assert all(source in args for source in doc["sources"])
    assert doc["fullStrict"] is False and doc["finalAdmission"] is False
    assert doc["scopedStrictAccepted"] is (status=="verified-scoped")
    assert doc["compilerActions"]==1 and doc["discoveryActions"]==len(doc["discovery"])==2
    assert [a["role"] for a in doc["discovery"]]==["version","sdk"]
    if operation=="observe":
        proof=doc["formalProof"]
        assert read_json(Path(doc["raw"]["program"]))["formalProof"]==proof
        assert proof["status"]==("observed" if label=="observe-positive" else "not-applicable")
        assert proof["finalAdmission"] is False
        assert tuple(x["id"] for x in proof["obligations"])==IDS
        graph=proof["ruleGraph"]
        assert graph["schema"]=="cxc.native-formal-rule-graph.v2"
        assert graph["scope"]==proof["scope"] and graph["registryRevision"]==1
        assert tuple(r["id"] for r in graph["rules"])==IDS
    text=(root/(label+".stdout")).read_text()
    if machine:assert one_json(text)==doc,label
    else:fresh_text(text,doc)
    return {"label":label,"kind":"fresh","presentation":"json" if machine else "text",
            "status":status,"exitCode":rc,"retainedCompileActions":1,"retainedDiscoveryActions":2}

def recorded_scope(original):
    proof=original.get("formalProof")
    if proof:return proof["scope"]
    return "native-runtime-scope-v1" if original.get("safety") else ""

def projection(view,original,path):
    assert Path(view["path"])==Path(path).resolve()
    for name in ("schema","operation","status","exitCode","compiler","directory","sources","argv","raw","diagnostics"):
        assert view[name]==original[name],(name,view[name],original[name])
    assert view["scope"]==recorded_scope(original)
    assert view["scopedStrictAcceptedHistorical"] is original["scopedStrictAccepted"]
    assert view["recordedCompilerActions"]==original["compilerActions"]
    assert view["recordedDiscoveryActions"]==original["discoveryActions"]
    assert view["formalProof"]==original.get("formalProof")
    assert view["programComplete"]==original.get("programComplete")
    if original.get("reason"):assert view["reason"]==original["reason"]

def verify_frontier(frontier,original):
    proof=original.get("formalProof",{})
    obligations=proof.get("obligations",[])
    candidate=next((x for x in obligations if x["state"]!="observed"),None)
    graph=proof.get("ruleGraph")
    assert frontier["recordedCandidate"]==candidate
    assert frontier["refused"]==[x["id"] for x in obligations if x["state"]=="refused"]
    if not graph:
        assert frontier["status"]=="graph-unavailable" and frontier["ready"]==frontier["blocked"]==[]
        assert "not a proved-ready" in frontier["detail"]
        return
    if proof["status"]=="not-applicable":
        assert frontier["status"]=="scope-not-selected" and frontier["ready"]==frontier["blocked"]==[]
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

def transition_rows(previous,current):
    a=previous.get("formalProof",{}).get("obligations",[])
    b={x["id"]:x for x in current.get("formalProof",{}).get("obligations",[])}
    return [{"id":x["id"],"previousState":x["state"],"currentState":b[x["id"]]["state"],
             "previousReason":x["reason"],"currentReason":b[x["id"]]["reason"],
             "changed":(x["state"],x["reason"])!=(b[x["id"]]["state"],b[x["id"]]["reason"])}
            for x in a]

def safe_text(text):
    # Actual historical renderer escapes control bytes as double slash-x.
    return "".join(("\\\\x%02x"%ord(c)) if ord(c)<32 or ord(c)==127 else c for c in str(text))

def view_task_lines(lines,original,path):
    required=[
        "receipt: "+safe_text(Path(path).resolve()),
        "recorded schema: "+original["schema"],
        "recorded operation: "+original["operation"],
        f'recorded status: {original["status"]} (exit {original["exitCode"]})',
        "compiler: "+safe_text(original["compiler"]),"evidence: "+safe_text(original["directory"]),
        *["source: "+safe_text(source) for source in original["sources"]],
        "scopedStrictAcceptedHistorical="+bit(original["scopedStrictAccepted"]),
    ]
    proof=original.get("formalProof")
    scope=recorded_scope(original)
    if scope:required.append("scope: "+scope)
    if original.get("reason"):required.append("recorded reason: "+safe_text(original["reason"]))
    raw=original["raw"]
    for key in ("versionStdout","versionStderr","sdkStdout","sdkStderr","compilerStdout","compilerStderr",
                "object","program","safety","typed","dependencies","diagnostics"):
        if key in raw:required.append("recorded raw "+key+": "+safe_text(raw[key]))
    for item in (proof or {}).get("obligations",[]):
        required.append("obligation: "+item["id"]+" "+item["state"]+
                        (" "+safe_text(item["reason"]) if item["reason"] else ""))
    for diag in original["diagnostics"]:
        line="diagnostic: "+(diag.get("code") or diag["stage"])+" "+safe_text(diag["message"])
        if diag.get("source"):
            line+=" at "+safe_text(diag["source"])
            if type(diag.get("line")) is int and type(diag.get("column")) is int:
                line+=f':{diag["line"]}:{diag["column"]}'
        required.append(line)
    assert lines[:len(required)]==required,(lines,required)
    return lines[len(required):]

def view_text(text,operation,rc,args):
    lines=text.splitlines()
    status_line=lines[1]
    allowed=("historical",) if rc==3 else ("invalid","incomparable")
    status=next((s for s in allowed if status_line==f"view status: {s} (exit {rc})"),None)
    assert status is not None,(status_line,rc)
    header=[f"strict {operation}: historical evidence (not a current check)",status_line,
            "historical=true","currentProof=false","fullStrict=false","finalAdmission=false",
            "compilerActions=0","discoveryActions=0","targetActions=0"]
    assert lines[:len(header)]==header
    rest=lines[len(header):]
    if status=="invalid":
        assert rest and rest[0].startswith("reason: ")
        return status
    if operation=="compare":
        assert rest[0]=="comparison, not a proof" and rest[1].startswith("comparison reason: ")
        assert rest[2]=="previous:"
        old,new=read_json(Path(args[2])),read_json(Path(args[3]))
        remaining=view_task_lines(rest[3:],old,args[2]);assert remaining[0]=="current:"
        remaining=view_task_lines(remaining[1:],new,args[3])
        if status=="incomparable":assert not any(x.startswith("transition: ") for x in remaining)
        else:
            for x in transition_rows(old,new):
                line=f'transition: {x["id"]} {x["previousState"]} -> {x["currentState"]}'
                if x["previousReason"] or x["currentReason"]:
                    line+=" reason: "+safe_text(x["previousReason"] or "")+" -> "+safe_text(x["currentReason"] or "")
                assert line in remaining
        return status
    original=read_json(Path(args[2]))
    remaining=view_task_lines(rest,original,args[2])
    proof=original.get("formalProof",{});graph=proof.get("ruleGraph")
    if operation=="rules":
        if not graph:assert remaining[0]=="rule graph: unavailable (not recorded)"
        else:
            assert remaining[0]=="rule graph: "+graph["schema"]
            assert remaining[1]==f'registry revision: {graph["registryRevision"]}'
            i=2
            for rule in graph["rules"]:
                assert remaining[i]==f'rule: {rule["id"]} {rule["implementation"]}';i+=1
                for key in ("prerequisites","requirements","invalidatedBy","diagnostics"):
                    prefix="  "+key+": ";assert remaining[i].startswith(prefix)
                    assert json.loads(remaining[i][len(prefix):])==rule[key];i+=1
            for category in graph["diagnosticCategories"]:
                prefix="diagnostic category: ";assert remaining[i].startswith(prefix)
                assert one_json(remaining[i][len(prefix):])==category;i+=1
    elif "--next" in args:
        assert remaining[0].startswith("frontier: ") and remaining[1].startswith("frontier detail: ")
        candidate=next((x for x in proof.get("obligations",[]) if x["state"]!="observed"),None)
        records=[line for line in remaining if line.startswith("recorded candidate: ")]
        if candidate is None:assert not records
        else:assert one_json(records[0][len("recorded candidate: "):])==candidate
        if not graph:
            assert remaining[0]=="frontier: graph-unavailable"
            assert not any(line.startswith("ready pending: ") for line in remaining)
        else:
            expected={"recordedCandidate":candidate,
                      "refused":[x["id"] for x in proof["obligations"] if x["state"]=="refused"]}
            expected["ready"]=[line[len("ready pending: "):] for line in remaining if line.startswith("ready pending: ")]
            blocks=[line[len("blocked: "):] for line in remaining if line.startswith("blocked: ")]
            expected["blocked"]=json.loads(blocks[0]) if blocks else []
            expected["status"]=remaining[0][len("frontier: "):]
            expected["detail"]=remaining[1][len("frontier detail: "):]
            verify_frontier(expected,original)
    else:assert remaining[0]==("rule graph: recorded historical metadata" if graph else "rule graph: unavailable (not recorded)")
    return status

def view_json(doc,operation,rc,args):
    assert doc["schema"]=="cx.strict.view.v2" and doc["view"]==operation and doc["exitCode"]==rc
    assert doc["historical"] is True
    assert doc["currentProof"] is doc["fullStrict"] is doc["finalAdmission"] is False
    assert doc["compilerActions"]==doc["discoveryActions"]==doc["targetActions"]==0
    assert doc["nextRequested"] is False
    status=doc["status"]
    if status=="invalid":
        assert rc==2 and doc["reason"];return status
    if operation=="compare":
        old,new=read_json(Path(args[2])),read_json(Path(args[3]))
        projection(doc["previous"],old,args[2]);projection(doc["current"],new,args[3])
        if doc["comparable"]:
            assert rc==3 and status=="historical"
            assert doc["transitions"]==transition_rows(old,new)
        else:
            assert rc==2 and status=="incomparable" and doc["comparisonReason"] and doc["transitions"]==[]
        return status
    assert rc==3 and status=="historical"
    original=read_json(Path(args[2]))
    projection(doc["receipt"],original,args[2])
    graph=original.get("formalProof",{}).get("ruleGraph")
    assert doc["graphAvailable"] is (graph is not None)
    if operation=="rules":assert doc["ruleGraph"]==graph
    else:verify_frontier(doc["frontier"],original)
    return status

def retained(root,cx,compiler,module):
    ledger=read_json(root/"formal-actions.json")
    assert ledger["schema"]=="cxc.formal-action-receipts/1" and ledger["directory"]==str(root)
    actions=ledger["actions"]
    assert set(actions)==set(FRESH)|set(VIEWS)|{"old-formal-alias"}
    assert len(actions)==23
    prior=Path(ledger["resumeFrom"]).resolve(strict=True) if ledger["resumeFrom"] else None
    prior_actions={}
    if prior:
        previous=read_json(prior/"formal-actions.json")
        assert previous["schema"]==ledger["schema"] and previous["directory"]==str(prior)
        prior_actions=previous["actions"]
    result=[]
    for label,row in actions.items():
        origin=Path(row["rawOrigin"]).resolve(strict=True)
        assert origin in (root,prior) and row["expectedRc"]==row["rc"]
        if origin!=root:
            saved=prior_actions[label]
            assert row["retainedFrom"]==str(prior)
            for field in ("argv","rc","rawOrigin","inputs","outputs"):
                assert row[field]==saved[field],(label,field)
        assert row["status"] in ("observed","pending","expected-refusal")
        assert module.same_files(row["outputs"]),label
        idx=row["argv"].index(str(cx));args=row["argv"][idx+1:]
        if label in FRESH:result.append(fresh_view(origin,label,args,row,compiler));continue
        if label=="old-formal-alias":
            # Old public alias rejection belongs to the semantic/query gate.
            assert args[0]=="formal" and row["rc"]==2 and row["status"]=="expected-refusal"
            result.append({"label":label,"kind":"old-alias-rejection-retained",
                           "exitCode":row["rc"],"retainedCompileActions":0,"retainedDiscoveryActions":0})
            continue
        assert args[0]=="strict" and args[1] in ("inspect","compare","rules"),(label,args)
        operation,wanted_status,rc,machine=VIEWS[label]
        assert args[1]==operation and row["rc"]==rc and ("--json" in args)==machine,(label,args,row["rc"])
        text=(origin/(label+".stdout")).read_text()
        status=view_json(one_json(text),operation,rc,args) if machine else view_text(text,operation,rc,args)
        assert status==wanted_status,(label,status,wanted_status)
        result.append({"label":label,"kind":"historical","presentation":"json" if machine else "text",
                       "status":status,"exitCode":rc,"retainedCompileActions":0,"retainedDiscoveryActions":0})
    return result

def focused_help(cx,ledger,strace):
    src=Path(__file__).resolve().parents[1]/"src"
    args_header=(src/"formal_arguments.hpp").read_text();parser=(src/"formal_arguments.cpp").read_text()
    catalog=(src/"formal_catalog.hpp").read_text();command=(src/"formal_command.cpp").read_text()
    for key,value in (("command_name","strict"),("observe_name","observe"),("check_name","check"),
                      ("inspect_name","inspect"),("compare_name","compare"),("rules_name","rules"),("next_option","--next")):
        assert f'inline constexpr char {key}[]="{value}";' in args_header
    assert "choices({check_name,observe_name,inspect_name,compare_name,rules_name})->required()" in catalog
    assert "historical views do not accept compiler options" in parser and "--next is an inspect text option, exclusive with --json" in parser
    assert '"cx.strict.help.v2"' in command
    assert 'return cx::formal::entry(args);' in (src/"main.cpp").read_text()
    assert 'return cx::formal::entry(args);' in (src/"formal_main.cpp").read_text()
    label="strict-focused-help"
    trace=ledger.directory/(label+".trace")
    ledger.run(label,[strace,"-f","-qq","-e","trace=execve,execveat,connect","-s","8192",
                      "-o",trace,cx,"strict","--help","--json"],
               inputs=[cx,*[src/n for n in ("formal_arguments.hpp","formal_arguments.cpp","formal_catalog.hpp",
                                          "formal_command.cpp","main.cpp","formal_main.cpp")]],
               outputs=[trace],expected_rc=0,timeout=60)
    raw=trace.read_text()
    executed=re.findall(r'execve\("([^"]+)"',raw)
    assert executed==[str(cx)] and "execveat(" not in raw and "connect(" not in raw
    doc=read_json(ledger.directory/(label+".stdout"))
    assert set(doc)=={"schema","usage"} and doc["schema"]=="cx.strict.help.v2"
    usage=doc["usage"]
    expected=[
        "Run a fresh scoped CXC Strict check or inspect historical proof evidence",
        "","cx strict observe PROVIDER CONSUMER --cxc PREFIX/bin/cxc --out NEW_DIRECTORY",
        "cx strict check SOURCE --cxc PREFIX/bin/cxc --out NEW_DIRECTORY",
        "cx strict inspect RECEIPT [--next|--json]","cx strict compare OLD NEW [--json]",
        "cx strict rules RECEIPT [--json]","","COMPILER OPTIONS (check and observe only)",
    ]
    assert usage.splitlines()[:len(expected)]==expected
    assert "cx formal " not in usage
    assert (ledger.directory/(label+".stderr")).read_text()==""
    ledger.observe(label,"observed","actual V2 focused JSON help and source shared registration, sole CX exec")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True);p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--semantic-receipts",type=Path,required=True)
    p.add_argument("--ledger-module",type=Path,required=True);p.add_argument("--out",type=Path,required=True)
    p.add_argument("--strace",default="strace");a=p.parse_args()
    cx=a.cx.resolve(strict=True);compiler=a.cxc.resolve(strict=True);root=a.semantic_receipts.resolve(strict=True)
    module=load_ledger(a.ledger_module.resolve(strict=True))
    observations=retained(root,cx,compiler,module)
    compiles=sum(row["retainedCompileActions"] for row in observations)
    discovery=sum(row["retainedDiscoveryActions"] for row in observations)
    assert len(observations)==23 and (compiles,discovery)==(5,10)
    ledger=module.ActionLedger(a.out)
    focused_help(cx,ledger,Path(shutil.which(a.strace) or a.strace).resolve(strict=True))
    result={"schema":"cx.strict.presentation-observation.v2","semanticReceipts":str(root),
            "retainedActions":len(observations),"retainedPresentations":observations,
            "retainedCompilerActions":compiles,"retainedCompilerDiscoveryActions":discovery,
            "freshCXHelpActions":len(ledger.actions),"freshCompilerActions":0,
            "fullMainCatalogPending":True,"currentProof":False,"fullStrict":False}
    assert result["freshCXHelpActions"]==1
    (ledger.directory/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
