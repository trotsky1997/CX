"""Real native imported combined rotation plus independent physical file evidence."""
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
    name="cx-native-logging-combined-rotation-test"
    with tempfile.TemporaryDirectory(prefix="cx-owned-log-rotation-") as td:
        root=Path(td)
        sentinel=root/"active.log.combined.1"
        sentinel.write_bytes(b"caller-owned unrelated")
        r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
            cwd=a.workspace,capture_output=True,text=True,timeout=780,
            env={**os.environ,"CX_ROTATION_TEST_ROOT":str(root)})
        print("actual public logging sinks",r.returncode,r.stdout,r.stderr,flush=True)
        assert r.returncode==0
        d=json.loads(r.stdout)
        assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
        row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
        assert row["body_completed"] and row["teardown_completed"] and row["status"]=="passed"
        assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
        first,counts=[json.loads(line) for line in bytes(row["output"]["stdout_bytes"]).splitlines()]
        assert first["message"]=="first" and first["category"]=="combined"
        assert counts=={"age":10,"size":1024,"retained":2,"pruned_old":True}
        assert sentinel.read_bytes()==b"caller-owned unrelated"
        assert {x.name for x in root.iterdir()}=={"active.log","active.log.combined.1","active.log.combined.3","active.log.combined.4"}
        observed={}
        for filename in ("active.log","active.log.combined.3","active.log.combined.4"):
            physical=(root/filename).read_text()
            print("actual physical JSONL",filename,repr(physical),flush=True)
            assert physical.endswith("\n") and "\n\n" not in physical
            observed[filename]=[json.loads(line)["message"] for line in physical.splitlines()]
        assert observed=={"active.log":["fifth"],"active.log.combined.3":["L"*1500],"active.log.combined.4":["third","fourth"]}
        print("physical age and size archives; oversized record intact; caller sentinel preserved, own retention2, reopen append")
if __name__=="__main__":
    main()
