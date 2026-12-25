"""Actual factory nonfatal ownership via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-factory-failure-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual factory-failure module",r.returncode,r.stdout,r.stderr,flush=True)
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
    assert len(pairs)==6
    wanted=[("ordinary","construction","C1D1"),("composed","setup","C1S1C2S2C3D3T2T1D2D1"),("parameter","body","C1D1")]
    for (report,trace),(name,phase,expected) in zip(pairs[:3],wanted):
        assert report["exit_code"]==1 and report["failed"]==1 and not report["cancelled"] and trace==expected
        row=report["tests"][0]
        assert row["info"]["name"].startswith(name)
        assert row["status"]=="failed" and len(row["events"])==1
        event=row["events"][0]
        assert (event["kind"],event["phase"],event["message"],event["fatal"])==("assertion",phase,"factory rejected",False)
        assert event["source"]["line"]>0
        if name=="ordinary": assert not row["setup_started"] and not row["body_started"] and not row["teardown_started"]
        if name=="composed": assert row["setup_completed"] and not row["body_started"] and row["teardown_completed"]
        if name=="parameter": assert row["body_completed"] and row["teardown_completed"]
    for (normal,trace),wanted in zip(pairs[3:],("C1S1B1T1D1","C1S1C2S2C3S3C4S4T4T3T2T1D4D3D2D1","C1S1P7T1D1")):
        assert normal["exit_code"]==0 and normal["passed"]==1 and trace==wanted
    print("actual ordinary/parameter factory release before hooks, composite failed child released before reverse earlier cleanup, real failure source and normal control")
if __name__=="__main__":
    main()
