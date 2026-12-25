"""Run actual typed JSON table rows after source teardown and inspect real registration issues."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    run=subprocess.run([runner,"--tag","json-table","--format","json"],capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual table child",run.returncode,run.stdout,run.stderr)
    assert run.stderr.splitlines()==["indexed:1:1:Row failed typed decoding","named:1:valid:Duplicate row name",
        "named:2::Invalid row name","named:3:bad-type:Row failed typed decoding"]
    doc=json.loads(run.stdout)
    assert (doc["selected"],doc["passed"],doc["failed"],doc["skipped"])==(4,2,2,0)
    assert len({r["info"]["id"] for r in doc["tests"]})==4
    names=set()
    for r in doc["tests"]:
        name=r["info"]["name"]; names.add(name)
        matching=name.endswith(":0") or name.endswith(":valid")
        actual="owned-first-value-abcdefghijklmnopqrstuvwxyz" if matching else "owned-later-value-abcdefghijklmnopqrstuvwxyz"
        expected=actual if matching else "different"
        assert r["output"]["stdout"]==f"actual:{actual};expected:{expected};"
        event,=r["events"]
        assert event["passed"]==matching and event["expression"]=="decoded strings equal" and event["source"]["line"]>0
        assert r["body_completed"] and r["teardown_completed"]
    assert names=={"indexed/case:9:index:1:0","indexed/case:9:index:1:2",
                   "named/case:12:name:5:valid","named/case:12:name:5:later"}
    print("actual original row IDs, owned decoded data, row-level issues, four real callbacks/cleanup and failure exit verified")
if __name__=="__main__":
    main()
