"""Exercise original Capnp split package fixture and independent local ownership/patch traces."""
import argparse
import json
from pathlib import Path
import subprocess
import re

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-capnp-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual original Capnp project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(2,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)=={"owning_typed_roundtrip","dynamic_schema_and_patch"}
    cap={}
    for name,r in rows.items():
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        cap[name]=bytes(r["output"]["stdout_bytes"]).decode()
    assert re.fullmatch(r"typed:17,owned-text;wire-bytes:([1-9][0-9]*);",cap["owning_typed_roundtrip"])
    assert re.fullmatch(r"input-accepted:1;old:3,first;new:42,first;original-bytes:([1-9][0-9]*);patched-bytes:([1-9][0-9]*);",cap["dynamic_schema_and_patch"])
    print("actual original two Capnp cases: own typed roundtrip, dynamic schema edit and preserved original")
if __name__=="__main__":
    main()
