"""Actual import-only cx.test property/named case native runner."""
import argparse
import json
import re
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-property-module-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual public property module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    case=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert case["status"]=="passed" and case["body_completed"] and case["teardown_completed"]
    assert case["events"] and all(e["passed"] and e["source"]["line"]>0 for e in case["events"])
    raw=bytes(case["output"]["stdout_bytes"])
    lines=raw.decode().splitlines()
    assert len(lines)==7
    repeated,selected=json.loads(lines[4]),json.loads(lines[6])
    assert repeated["failed"]==4 and repeated["exit_code"]==1
    assert selected["failed"]==1 and selected["exit_code"]==1
    def observed(row,trace):
        event,=row["events"]
        assert row["status"]=="failed" and row["body_completed"] and row["teardown_completed"]
        assert not event["passed"] and event["source"]["line"]>0
        msg=re.fullmatch(r"seed=(\d+) trial=0 shrink_attempts=2 counterexample=(\d+)",event["message"])
        assert msg
        m=re.fullmatch(r"input=(\d+);trial=0;sample=(\d+);predicate=\1:\2;shrink=\2;predicate=\1:0;predicate=\1:(\d+);describe=\3",trace)
        assert m and int(m[3])==int(m[2])-1==int(msg[2])
        assert int(m[1]) in {7,31} and 20<=int(m[2])<20+int(m[1])
        return row["info"]["id"],int(msg[1]),trace
    rows=repeated["tests"]
    assert [t["repetition"] for t in rows]==[0,0,1,1]
    seen=[observed(t,trace) for t,trace in zip(rows,lines[:4])]
    assert seen[:2]==seen[2:] and seen[0][1]!=seen[1][1]
    assert observed(selected["tests"][0],lines[5])==seen[1]
    print("actual import-only property seed ownership, shrink and selected replay")
if __name__=="__main__":
    main()
