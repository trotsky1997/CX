"""Genuine selected API example through the native runner and real handler observations."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    name="cx-api-test-example"
    r=subprocess.run([str(args.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual API example",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    doc=json.loads(r.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(3,0,0)
    cases=doc["unitRunners"][name+"/unit"]["report"]["tests"]
    expected={"typed_message":b"status:200;text:hello;calls:1",
              "invalid_model":b"status:422;problem:422;calls:0",
              "exposed_openapi":b"status:200;operation:echo;media:1;calls:0"}
    assert len(cases)==len(expected)
    assert {row["info"]["name"] for row in cases}==set(expected)
    for row in cases:
        assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
        assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
        assert bytes(row["output"]["stdout_bytes"])==expected[row["info"]["name"]]
    print("actual 200/422/200; handler counts 1/0/0; exported OpenAPI echo application/json")
if __name__=="__main__":
    main()
