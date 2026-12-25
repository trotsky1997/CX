"""Real native imported fanout/rotation plus independent physical file evidence."""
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
    name="cx-native-logging-fanout-rotation-test"
    with tempfile.TemporaryDirectory(prefix="cx-owned-log-rotation-") as td:
        root=Path(td)
        sentinel=root/"active.log.time.1"
        sentinel.write_bytes(b"caller-owned unrelated")
        r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
            cwd=a.workspace,capture_output=True,text=True,timeout=780,
            env={**os.environ,"CX_ROTATION_TEST_ROOT":str(root)})
        print("actual public logging sinks",r.returncode,r.stdout,r.stderr,flush=True)
        assert r.returncode==0
        d=json.loads(r.stdout)
        assert (d["passed"],d["failed"],d["skipped"])==(2,0,0)
        rows={t["info"]["name"]:t for t in d["unitRunners"][name+"/unit"]["report"]["tests"]}
        assert set(rows)=={"fanout","time-rotation"}
        for row in rows.values():
            assert row["body_completed"] and row["teardown_completed"] and row["status"]=="passed"
            assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
        assert bytes(rows["fanout"]["output"]["stdout_bytes"])==b"write=1/1;flush=1/1;record=delivered;remaining=0/1"
        assert bytes(rows["time-rotation"]["output"]["stdout_bytes"])==b"boundary=10;pruned2=1;retained3=1;retained4=1;unrelated1=1;no5=1;plain-lines=2"
        assert sentinel.read_bytes()==b"caller-owned unrelated"
        assert {x.name for x in root.iterdir()}=={"active.log","active.log.time.1","active.log.time.3","active.log.time.4","plain.log"}
        observed={}
        for filename in ("active.log","active.log.time.3","active.log.time.4"):
            physical=(root/filename).read_text()
            print("actual physical JSONL",filename,repr(physical),flush=True)
            assert physical.endswith("\n") and "\n\n" not in physical
            messages=[json.loads(line)["message"] for line in physical.splitlines()]
            observed[filename]=messages
        assert observed=={"active.log":["fourth","reopened"],"active.log.time.3":["second"],"active.log.time.4":["third"]}
        plain=(root/"plain.log").read_text()
        assert plain.endswith("\n") and len(plain.splitlines())==2 and all('message="plain"' in line for line in plain.splitlines())
        print("actual owned JSONL file messages",observed,"caller-owned sentinel intact","plain=",repr(plain))
if __name__=="__main__":
    main()
