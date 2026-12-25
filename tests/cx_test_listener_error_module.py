"""Actual standalone listener exceptions and completed fixture lifetime."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-listener-error-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual native listener workspace",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    unit=d["unitRunners"][name+"/unit"]
    exe=Path(unit["program"]).resolve(strict=True)
    for mode in ("start","failure","end","ordinary"):
        child=subprocess.run([str(exe),"--fixture-listener",mode],cwd=a.workspace,
            capture_output=True,text=True,timeout=30)
        print("actual listener child",mode,child.returncode,child.stdout,child.stderr,flush=True)
        assert child.returncode==(1 if mode=="ordinary" else 2) and child.stderr==""
        trace,encoded=child.stdout.split("JSON-BEGIN\n",1)
        expected=["TRACE:"+("" if mode=="start" else "CSBTDL" if mode=="ordinary" else "CSBTD"),"start:listener/a"]
        if mode!="start": expected+=["failure:listener/a"]
        if mode in ("end","ordinary"): expected+=["end:listener/a"]
        if mode=="ordinary": expected+=["start:listener/b","end:listener/b"]
        assert trace.splitlines()==expected+["RESTORED:1"]
        result=json.loads(encoded)
        assert result["selected"]==2 and not result["cancelled"] and result["exit_code"]==child.returncode
        assert result["error"]==("" if mode=="ordinary" else "cx-test runner could not complete: listener "+mode)
        assert len(result["tests"])==(0 if mode=="start" else 2 if mode=="ordinary" else 1)
        if mode!="start":
            row=result["tests"][0]
            assert row["status"]=="failed" and row["body_completed"] and row["teardown_completed"]
            assert row["output"]["stdout"]=="CSBTD" and row["output"]["stderr"]=="body err"
            assert len(row["events"])==1 and row["events"][0]["source"]["line"]>0
            assert row["events"][0]["message"]=="actual fixture body failure"
    print("actual listener start/failure/end exceptions preserve correct completed cases, resource lifetime, caller streams, exit2; normal control exit1")
if __name__=="__main__":
    main()
