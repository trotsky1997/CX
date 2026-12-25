"""Exercise original lint implementation and independently observe safe local edits."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-cxlint-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original cxlint project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(4,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)=={"rule_selection_and_trailing_whitespace","safe_edit_application","typed_facts_produce_no_fix_findings","standalone_ignored_result_preserves_statement_tokens"}
    cap={}
    for n,r in rows.items():
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        cap[n]=json.loads(bytes(r["output"]["stdout_bytes"]))
    selected=cap["rule_selection_and_trailing_whitespace"]
    assert selected["excluded_matches"]==0
    assert selected["selected"] and all(f["rule"]=="cx.style.trailing-whitespace" and f["offset"]==14 and f["length"]==2 for f in selected["selected"]),selected
    edit=cap["safe_edit_application"]
    original=b"int value = 1;  \n"
    for e in sorted(edit["edits"],key=lambda e:e["offset"],reverse=True):
        off,length=e["offset"],e["length"]
        assert 0<=off<=off+length<=len(original)
        original=original[:off]+e["replacement"].encode()+original[off+length:]
    assert original==edit["edited"].encode()==b"int value = 1;\n"
    typed=cap["typed_facts_produce_no_fix_findings"]
    assert typed and all(f["rule"]=="cx.ignored-result" and f["edit"] is None and f["offset"]==8 and f["length"]==6 for f in typed),typed
    standalone=cap["standalone_ignored_result_preserves_statement_tokens"]
    f=standalone["finding"]
    e=f["edit"]
    source=b"  f() \t; "
    assert f["rule"]=="cx.ignored-result" and f["offset"]==2 and f["length"]==3
    applied=source[:e["offset"]]+e["replacement"].encode()+source[e["offset"]+e["length"]:]
    assert applied==standalone["applied"].encode()==b"  (void)(f()) \t; "
    print("actual original four cxlint cases: selected rule, exact applied local edit, no-fix typed rule, standalone fix")
if __name__=="__main__":
    main()
