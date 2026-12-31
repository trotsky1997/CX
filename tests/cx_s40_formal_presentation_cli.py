#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""S40 actual cx formal presentation, using retained semantic action receipts.

Never rerun the compiler to compare presenters. One actual focused
formal help-only invocation is recorded and must execute only CX.
Full CX catalog discovery is deferred until actual full Native main.
"""
import argparse
import importlib.util
import json
import re
import shutil
import sys
from pathlib import Path

CASES={
    "observe-positive":("observe","pending",3,False),
    "observe-unguarded":("observe","pending",3,True),
    "observe-wrong":("observe","pending",3,True),
    "strict-safe":("strict","verified-scoped",0,False),
    "strict-refused":("strict","refused",1,False),
    "strict-pending":("strict","pending",3,False),
    "strict-semantic-refused":("strict","refused",1,True),
    "missing-source":("strict","invalid",2,True),
}

def one_json(text):
    # json.loads disallows extraneous stdout other than whitespace.
    doc=json.loads(text)
    assert isinstance(doc,dict)
    return doc

def bit(value):
    assert type(value) is bool
    return str(value).lower()

def load_ledger(path):
    sys.dont_write_bytecode=True
    spec=importlib.util.spec_from_file_location("native_formal_action_receipt",path)
    assert spec and spec.loader
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

def verify_task(doc,operation,status,rc,task,compiler,cli_argv):
    assert doc["schema"]=="cx.formal.task.v1"
    assert (doc["operation"],doc["status"],doc["exitCode"])==(operation,status,rc)
    assert doc["directory"]==str(task) and doc["compiler"]==str(compiler)
    assert isinstance(doc["sources"],list) and doc["sources"]
    assert all(isinstance(source,str) and source in cli_argv for source in doc["sources"])
    assert doc["fullStrict"] is False
    assert doc["scopedStrictAccepted"] is (status=="verified-scoped")
    # The first scope is not complete-project or final Native admission.
    assert doc["finalAdmission"] is False
    assert doc["compilerActions"]==1 and type(doc["compilerExit"]) is int
    assert isinstance(doc["discovery"],list) and doc["discoveryActions"]==len(doc["discovery"])==2
    assert isinstance(doc["argv"],list) and doc["argv"][0]==str(compiler)
    assert isinstance(doc["raw"],dict) and doc["raw"]
    # Raw map names planned paths even when a refused compile did not
    # produce an object/fact file. Check actual presence separately.
    common={"versionStdout","versionStderr","sdkStdout","sdkStderr","compilerStdout","compilerStderr","object"}
    expected=common|({"program"} if operation=="observe" else {"safety","typed","dependencies","diagnostics"})
    assert set(doc["raw"])==expected
    for value in doc["raw"].values():
        assert isinstance(value,str)
        path=Path(value).resolve()
        assert path.is_relative_to(task)
        if path.exists():assert path.is_file()
    for key in common-{"object"}:
        assert Path(doc["raw"][key]).is_file()
    assert Path(doc["raw"]["object"]).exists()==(operation=="observe" or status=="verified-scoped")
    if operation=="observe":assert Path(doc["raw"]["program"]).is_file()
    elif status=="verified-scoped":
        assert all(Path(doc["raw"][key]).is_file() for key in ("safety","typed","dependencies","diagnostics"))
    if operation=="observe" and "formalProof" in doc:
        assert doc["formalProof"]["finalAdmission"] is False

def verify_text(text,doc):
    lines=text.splitlines()
    required=[
        f'formal: {doc["status"]} (exit {doc["exitCode"]})',
        f'operation: {doc["operation"]}',
        f'compiler: {doc["compiler"]}',
        *[f"source: {source}" for source in doc["sources"]],
        f'evidence: {doc["directory"]}',
        "fullStrict=false",
        f'scopedStrictAccepted={bit(doc["scopedStrictAccepted"])}',
        f'finalAdmission={bit(doc["finalAdmission"])}',
    ]
    assert lines[:len(required)]==required,(required,lines)
    if "reason" in doc:assert f'reason: {doc["reason"]}' in lines[len(required):]
    proof=doc.get("formalProof",{})
    obligations=proof.get("obligations",[])
    if doc["operation"]=="observe":
        assert obligations and proof["finalAdmission"] is False
        assert f'scope: {proof["scope"]}' in lines[len(required):]
        states={item["state"] for item in obligations}
        assert "observed" in states and "pending" in states,states
    for item in obligations:
        expected=f'obligation: {item["id"]} {item["state"]}'
        if item.get("reason"):expected+=f' {item["reason"]}'
        assert expected in lines,(expected,lines)
    # Actual normalized diagnostics must render exactly, no invented
    # reason and no omitted location-independent compiler message.
    diagnostics=doc["diagnostics"]
    assert isinstance(diagnostics,list)
    expected_diagnostics=[f'diagnostic: {item.get("code") or item["stage"]} {item["message"]}' for item in diagnostics]
    actual_diagnostics=[line for line in lines[len(required):] if line.startswith("diagnostic: ")]
    assert actual_diagnostics==expected_diagnostics,(actual_diagnostics,expected_diagnostics)
    if doc["operation"]=="strict" and doc["status"] in ("refused","pending"):
        assert expected_diagnostics,doc

def verify_receipts(root,compiler,ledger_module):
    recorded=one_json((root/"formal-actions.json").read_text())
    assert recorded["schema"]=="cxc.formal-action-receipts/1"
    assert recorded["directory"]==str(root) and recorded["resumeFrom"] is None
    actions=recorded["actions"]
    assert set(actions)==set(CASES),(actions.keys(),CASES.keys())
    observations=[]
    for label,(operation,status,rc,machine) in CASES.items():
        row=actions[label]
        disposition={"verified-scoped":"observed","pending":"pending","refused":"expected-refusal","invalid":"expected-refusal"}[status]
        assert row["status"]==disposition and row["expectedRc"]==row["rc"]==rc,row
        assert row["rawOrigin"]==str(root)
        # Revalidate precise existing raw identities rather than executing.
        assert ledger_module.same_files(row["outputs"]),label
        text=(root/(label+".stdout")).read_text()
        task=root/(label+"-task")
        if label=="missing-source":
            assert not task.exists()
            doc=one_json(text)
            assert doc["exitCode"]==2
            if doc.get("schema")=="cx.formal.task.v1":
                assert doc["status"]=="invalid" and doc["compilerActions"]==0
                assert not doc["scopedStrictAccepted"] and not doc["fullStrict"]
            else:
                assert doc["format"]=="cx-error/1" and doc["error"]["message"]
        else:
            receipt=task/"receipt.json"
            doc=one_json(receipt.read_text())
            verify_task(doc,operation,status,rc,task,compiler,row["argv"])
            assert ("--json" in row["argv"])==machine,label
            if operation=="observe":
                proof=doc["formalProof"]
                assert proof["schema"]=="cxc.native-formal-observation.v1"
                assert proof["scope"]=="native.expected.normal-caller.v1"
                assert proof["status"]==("observed" if label=="observe-positive" else "not-applicable")
                expected_ids=("source-normal-handoff-effects","preopt-caller-abi","selected-caller-abi",
                    "physical-caller-footprint","normal-scalar-control","same-program-provider-machine",
                    "same-program-layout-elf","exceptional-control-lifetime","general-abi","final-strict-admission")
                assert tuple(item["id"] for item in proof["obligations"])==expected_ids
                # The presentation must retain the exact CXC report view,
                # not relabel an observed or not-applicable row as verified.
                program=one_json(Path(doc["raw"]["program"]).read_text())
                assert program["formalProof"]==proof
            if machine:assert one_json(text)==doc,label
            else:verify_text(text,doc)
        observations.append({"label":label,"status":status,"exitCode":rc,
                             "presentation":"json" if machine else "text",
                             "retainedCompileActions":0 if label=="missing-source" else doc["compilerActions"],
                             "retainedDiscoveryActions":0 if label=="missing-source" else doc["discoveryActions"],
                             "retained":True})
    return observations

def focused_help(cx,ledger,strace):
    # Actual focused and full main share the canonical parser/entry.
    source=Path(__file__).resolve().parents[1]/"src"
    args_header=(source/"formal_arguments.hpp").read_text()
    parser=(source/"formal_arguments.cpp").read_text()
    catalog=(source/"formal_catalog.hpp").read_text()
    command=(source/"formal_command.cpp").read_text()
    full_main=(source/"main.cpp").read_text()
    focused=(source/"formal_main.cpp").read_text()
    for key,value in (("command_name","formal"),("observe_name","observe"),("strict_name","strict"),
                      ("cxc_option","--cxc"),("out_option","--out"),("edition_option","--edition"),
                      ("include_option","--include"),("json_option","--json")):
        assert f'inline constexpr char {key}[]="{value}";' in args_header
    assert 'q.sources.size()!=(observe?2u:1u)' in parser
    assert 'if(observe&&q.edition!="23")' in parser
    assert 'app.command(command_name,command_description)' in catalog
    assert 'choices({observe_name,strict_name})->required();' in catalog
    assert 'cx::formal::describe_command(app,formal_metadata,options.json);' in full_main
    assert 'return cx::formal::entry(args);' in full_main and 'return cx::formal::entry(args);' in focused
    assert 'const auto state=parse_arguments(args,request,reason);' in command
    assert '"cx.formal.help.v1"' in command
    label="formal-focused-help"
    origin=Path(ledger.resume_from) if ledger.resume_from else ledger.directory
    trace=origin/(label+".trace")
    argv=[strace,"-f","-qq","-e","trace=execve,execveat,connect","-s","8192",
          "-o",trace,cx,"formal","--help","--json"]
    inputs=[cx,*[source/n for n in ("formal_arguments.hpp","formal_arguments.cpp","formal_catalog.hpp",
                                  "formal_command.cpp","main.cpp","formal_main.cpp")]]
    if ledger.resume_from:
        row=ledger.retain(label,argv,inputs=inputs,outputs=[trace],expected_rc=0)
    else:
        row=ledger.run(label,argv,inputs=inputs,outputs=[trace],expected_rc=0,timeout=60)
    raw=trace.read_text()
    executed=re.findall(r'execve\("([^"]+)"',raw)
    assert executed==[str(cx)] and "execveat(" not in raw and "connect(" not in raw,raw
    text=(origin/(label+".stdout")).read_text()
    assert (origin/(label+".stderr")).read_text()==""
    help_doc=one_json(text)
    assert set(help_doc)=={"schema","usage"} and help_doc["schema"]=="cx.formal.help.v1"
    usage=help_doc["usage"]
    assert usage.startswith("Run a fresh bounded CXC formal observation or scoped Strict check\n\n"
                            "cx formal observe PROVIDER CONSUMER --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\n"
                            "cx formal strict SOURCE --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\n\nOPTIONS\n"),usage
    for fragment in ("--cxc PATH","--out PATH","--edition 23|26|29","--include PATH (repeat)","--json","-h, --help"):
        assert fragment in usage,(fragment,usage)
    ledger.observe(label,"observed","actual focused formal help.v1 usage, shared parser/entry/catalog source boundary, sole CX exec")
    return 1

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--semantic-receipts",type=Path,required=True)
    p.add_argument("--ledger-module",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--resume-help-from",type=Path,
                   help="Re-observe the exact prior help action without any fresh process")
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);compiler=a.cxc.resolve(strict=True)
    semantic=a.semantic_receipts.resolve(strict=True)
    module=load_ledger(a.ledger_module.resolve(strict=True))
    # No semantic action can be started by this observer.
    observations=verify_receipts(semantic,compiler,module)
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    ledger=module.ActionLedger(a.out,resume_from=a.resume_help_from)
    commands=focused_help(cx,ledger,tracer)
    retained_compiles=sum(row["retainedCompileActions"] for row in observations)
    retained_discovery=sum(row["retainedDiscoveryActions"] for row in observations)
    assert retained_compiles==7 and retained_discovery==14
    result={"schema":"cx.formal.presentation-observation.v1",
            "semanticReceipts":str(semantic),"retainedSemanticActions":len(observations),
            "retainedCompilerActions":retained_compiles,"retainedCompilerDiscoveryActions":retained_discovery,
            "retainedPresentations":observations,
            "freshCXHelpActions":0 if ledger.resume_from else len(ledger.actions),
            "retainedCXHelpActions":len(ledger.actions) if ledger.resume_from else 0,
            "freshCompilerActions":0,"focusedFormalCommands":commands,
            "fullMainCatalogPending":True,"fullStrict":False}
    assert result["freshCXHelpActions"]+result["retainedCXHelpActions"]==1
    (ledger.directory/"presentation.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__":main()
