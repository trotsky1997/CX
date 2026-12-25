"""Actual owning ring/redactor and JSONL reader public module contract."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-logging-owning-json-test"
    with tempfile.TemporaryDirectory(prefix="cx-owned-json-log-") as temp:
        root=Path(temp)
        r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
            cwd=a.workspace,capture_output=True,text=True,timeout=780,
            env={**os.environ,"CX_LOG_JSON_FIXTURE_ROOT":str(root)})
        print("actual owning log consumer",r.returncode,r.stdout,r.stderr,flush=True)
        assert r.returncode==0
        d=json.loads(r.stdout)
        assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
        t=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
        assert t["status"]=="passed" and t["body_completed"] and t["teardown_completed"]
        assert t["events"] and all(e["passed"] and e["source"]["line"]>0 for e in t["events"])
        assert bytes(t["output"]["stdout_bytes"])==b"decoded=3;ring=2;overwritten=1;drained=2;limit-line=3;blank-line=4"
        physical=(root/"record.jsonl").read_text()
        assert physical.endswith("\n") and "\n\n" not in physical and "synthetic" not in physical
        rows=[json.loads(line) for line in physical.splitlines()]
        assert len(rows)==3
        assert [e["sequence"] for e in rows]==[1,2,3]
        assert [e["message"] for e in rows]==["redacted","public","redacted"]
        for i,e in enumerate(rows,1):
            assert [(f["name"],f["type"],f["value"]) for f in e["fields"]]==[
                ("alias","string","masked"),("value","uint64",i),("same","bool",True),
                ("same","string","owned\0value")]
        print("actual redacted public JSON Lines physical bytes",repr(physical),flush=True)
        print("actual decoded 3/ring 2/overwrite1/drain2; invalid limit line3 and blank line4")
if __name__=="__main__":
    main()
