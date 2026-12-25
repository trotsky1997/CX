"""Actual construction cancellation boundary via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-construction-stop-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual construction-stop module",r.returncode,r.stdout,r.stderr,flush=True)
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
        assert len(report["tests"])==1 and trace=="CD"
        row=report["tests"][0]
        assert row["info"]["id"]=="fixture/a"
        assert all(not row[flag] for flag in ("setup_started","setup_completed","body_started","body_completed","teardown_started","teardown_completed"))
        expected=[("skip","test cancelled after construction"),("assertion","factory nonfatal"),("exception","uncaught exception: factory exception"),("skip","factory explicit skip")][mode]
        assert [(e["kind"],e["message"]) for e in row["events"]]==[expected]
        assert row["events"][0]["phase"]=="construction"
        assert row["status"]==("failed" if mode in (1,2) else "skipped")
    normal,trace=pairs[-1]
    assert not normal["cancelled"] and normal["exit_code"]==0 and normal["passed"]==2 and trace=="CSBTDL"
    assert normal["tests"][0]["setup_completed"] and normal["tests"][0]["body_completed"] and normal["tests"][0]["teardown_completed"]
    print("actual construction cancellation: four CD traces, all setup/body/teardown flags false; genuine errors preserved, ordinary CSBTDL control")
if __name__=="__main__":
    main()
