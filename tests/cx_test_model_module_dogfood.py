"""Confirm actual imported cx.test.model package and child owned rows through public native runner."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-test-model-module-test"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    out=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual imported model table module",out.returncode,out.stdout,out.stderr,flush=True)
    assert out.returncode==0,(out.stdout,out.stderr)
    doc=json.loads(out.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(1,0,0)
    report=doc["unitRunners"][member+"/unit"]["report"]
    assert len(report["tests"])==1
    outer=report["tests"][0]
    assert outer["status"]=="passed" and outer["body_completed"] and outer["teardown_completed"]
    assert outer["events"] and all(e["passed"] and e["source"]["line"]>0 for e in outer["events"])
    prefix=b"registration:2;issues:1,2;observed:3,5,3,5;"
    raw=bytes(outer["output"]["stdout_bytes"])
    assert raw.startswith(prefix)
    nested=json.loads(raw[len(prefix):])
    assert len(nested["tests"])==4
    entries=nested["tests"]
    assert [r["info"]["name"] for r in entries]==[
        "double/case:12:name:5:first","double/case:13:name:6:second",
        "double/case:12:name:5:first","double/case:13:name:6:second"]
    assert [r["repetition"] for r in entries]==[0,0,1,1]
    assert entries[0]["info"]["id"]==entries[2]["info"]["id"]
    assert entries[1]["info"]["id"]==entries[3]["info"]["id"]
    assert entries[0]["info"]["id"]!=entries[1]["info"]["id"]
    assert all(r["status"]=="passed" and r["body_completed"] and r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"]) for r in entries)
    print("actual imported cx.test.model owned rows plus original-index registration errors and four nested invocations")
if __name__=="__main__":
    main()
