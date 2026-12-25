"""Actual imported cross-worker snapshot propagation."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-logging-propagation-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual context propagation module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"])
    first,second,third,state=[json.loads(line) for line in physical.splitlines()]
    assert [e["sequence"] for e in (first,second,third)]==[1,2,3]
    assert [(e["category"],e["message"]) for e in (first,second,third)]==[("request","worker nested"),("request","worker restored"),("unbound","explicit logger")]
    def fields(e): return [(f["name"],f["type"],f["value"]) for f in e["fields"]]
    assert fields(first)==[("id","string","r-2"),("task","string","worker")]
    assert fields(second)==[("id","string","r-2"),("task","string","parent")]
    assert fields(third)==[]
    assert state=={"worker_initially_empty":True,"worker_active":True,"nested":True,"restored":True,"cleared":True,"parent_category":"main"}
    print("actual worker nested/restored events and unbound isolation; worker TLS empty then active/restored/cleared")
if __name__=="__main__":
    main()
