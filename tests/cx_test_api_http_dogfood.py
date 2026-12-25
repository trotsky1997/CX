"""Exercise original local API TestClient fixture and independently observe handler outcomes."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-api-http-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=1000)
    print("actual original API HTTP project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(5,0,0)
    expected={
        "response_model":'status:200;body:{"id":7,"name":"Notebook"};',
        "typed_body_and_invalid_model":'valid:200;body:{"id":12,"name":"Pen"};invalid:422;problem:422;calls:1;',
        "parameter_decoding":'present:200;body:{"id":23,"name":"red blue active"};absent:200;optional-body:{"id":1,"name":"book"};',
        "parameter_errors":"validation-statuses:422,422,422;problem:422;calls:0;",
        "routing_and_methods":"routing:404,405;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(),(name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original five local API HTTP cases: typed response/body, parameters, rejected validation without handler and routing")
if __name__=="__main__":
    main()
