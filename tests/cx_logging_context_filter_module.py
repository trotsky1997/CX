"""Actual imported ContextLogger and explicit CoreRegex filtered child."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-logging-context-filter-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual context filter module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"])
    event,counts=[json.loads(line) for line in physical.splitlines()]
    assert event["category"]=="service.api" and event["level"]=="warn" and event["message"]=="accepted"
    assert event["source"]["line"]>0
    assert [(f["name"],f["type"],f["value"]) for f in event["fields"]]==[("request","string","nested"),("user","string","bob")]
    assert counts=={"emitted":1,"filtered":2,"attempts":2,"flushes":1}
    print("actual full-category acceptance with owned context, child attempts2/emitted1/filtered2/flush1")
if __name__=="__main__":
    main()
