"""Observe the actual imported optional parallel and async module execution."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-test-parallel-module-test","--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=240)
    print("actual module parallel consumer",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert doc["passed"]==2
    rows={r["info"]["name"]:r for r in doc["unitRunners"]["cx-native-test-parallel-module-test/unit"]["report"]["tests"]}
    a=rows["async"]; assert a["output"]["stdout"]=="start;resumed;destroy;returned;"
    assert [e["expression"] for e in a["events"]]==["async task completed","actual imported async adapter","frame guard destroyed"]
    assert all(e["passed"] for e in a["events"])
    b=rows["parallel"]; nested=json.loads(b["output"]["stdout"])
    assert nested["passed"]==2 and [r["info"]["name"] for r in nested["tests"]]==["a","b"]
    for r in nested["tests"]:
        event,=r["events"]; assert event["passed"] and event["expression"]=="two workers observed"
        assert r["teardown_completed"]
    assert b["events"][0]["passed"] and b["events"][0]["expression"]=="actual imported parallel joined"
    print("actual imported coroutine lifetime and two-worker nested trace verified")
if __name__=="__main__":
    main()
