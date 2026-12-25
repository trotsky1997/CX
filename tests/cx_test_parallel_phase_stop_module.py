"""Actual parallel fixture phase cancellation and caller listener replay."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-parallel-phase-stop-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual parallel phase-stop workspace",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["body_completed"] and row["teardown_completed"] and row["status"]=="passed"
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    trace,encoded=physical.split("JSON-BEGIN\n",1)
    assert trace.splitlines()==["TRACE:CD/CSTD/0/2/1","start:parallel/a:0","end:parallel/a:0",
        "start:parallel/b:0","failure:parallel/b:0","end:parallel/b:0"]
    actual=json.loads(encoded)
    assert actual["cancelled"] and actual["exit_code"]==2 and actual["selected"]==3
    assert (actual["passed"],actual["failed"],actual["skipped"])==(0,1,1)
    first,second=actual["tests"]
    assert (first["info"]["id"],first["status"])==("parallel/a","skipped")
    assert all(not first[f] for f in ("setup_started","body_started","teardown_started"))
    assert [(e["kind"],e["phase"],e["message"]) for e in first["events"]]==[("skip","construction","test cancelled after construction")]
    assert (second["info"]["id"],second["status"])==("parallel/b","failed")
    assert second["setup_completed"] and not second["body_started"] and second["teardown_completed"]
    assert [(e["kind"],e["phase"],e["message"]) for e in second["events"]]==[
        ("skip","setup","test cancelled after setup"),("assertion","teardown","actual cleanup failure")]
    assert second["events"][1]["source"]["line"]>0
    print("actual two joined workers cancel in distinct fixture phases, CD/CSTD, one failure replay, no queued test")
if __name__=="__main__":
    main()
