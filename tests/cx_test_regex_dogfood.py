"""Exercise original native Regex test member and actual match/replacement traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-regex-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original Regex project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(9,0,0)
    expected={
        "ecmascript_captures":"whole:3,9;captures:3,6,7,9;full:1,0;",
        "linear_engine_and_start":"linear:5,8;capture-support:0;missing:0;full:1;",
        "common_modes":"case:1;line:7,12;dot:1;",
        "find_split_and_replace":"match:1,3;4,7;split:a,b,c;limit:b345c;replace:aXb345c;",
        "replacement_template_expansion":"expanded:$:42/abc/abc42;",
        "unmatched_capture_policy":"unmatched:[];strict:1;",
        "template_errors_and_output_budget":"parse-error:1;budget:1;fits:abcabc;",
        "invalid_patterns_and_limits":"invalid:1;pattern-limit:1;input-limit:1;within:1;",
        "compiled_error_identifies_engine":"ecmascript-error:1;linear-error:1;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(), (name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual nine original regex cases: captures, linear offset, modes, split, template expansion and typed limits")
if __name__=="__main__":
    main()
