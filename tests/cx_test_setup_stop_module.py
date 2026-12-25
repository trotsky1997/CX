"""Actual setup cancellation boundary via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-setup-stop-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual setup-stop module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    pairs=[]
    while physical.strip():
        report,end=json.JSONDecoder().raw_decode(physical.lstrip())
        trail=physical.lstrip()[end:].lstrip()
        assert trail.startswith("TRACE:")
        trace,physical=trail.removeprefix("TRACE:").split("\n",1)
        pairs.append((report,trace))
    assert len(pairs)==5
    for mode,(report,trace) in enumerate(pairs[:4]):
        assert report["cancelled"] and report["exit_code"]==2 and report["selected"]==2
        assert len(report["tests"])==1 and trace=="CSTD"
        row=report["tests"][0]
        assert row["info"]["id"]=="fixture/a"
        assert row["setup_started"] and row["teardown_started"] and row["teardown_completed"]
        assert not row["body_started"] and not row["body_completed"]
        assert row["setup_completed"]==(mode!=2)
        expected=[("skip","setup","test cancelled after setup")] if mode==0 else [("assertion","setup","setup failure")] if mode==1 else [("skip","setup","fixture requested skip")] if mode==2 else [("skip","setup","test cancelled after setup"),("assertion","teardown","cleanup failure")]
        assert [(e["kind"],e["phase"],e["message"]) for e in row["events"]]==expected
        assert row["status"]==("failed" if mode in (1,3) else "skipped")
    pre,trace=pairs[-1]
    assert pre["cancelled"] and pre["exit_code"]==2 and pre["tests"]==[] and pre["skipped"]==0 and trace=="none"
    print("actual cancelled setup boundary: CSTD four independent invocations; existing failure/skip and cleanup failure preserved, no phantom later tests")
if __name__=="__main__":
    main()
