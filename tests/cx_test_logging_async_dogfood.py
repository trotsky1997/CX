"""Exercise original asynchronous Logging tests with real downstream/counter traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-logging-async-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original async logging project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(3,0,0)
    expected={
        "drains_queued_events_and_flushes":"fifo:first,second;flush-failures:0;stats:2,2,0,0;",
        "reports_downstream_failure_and_closed_submit":"flush-failures:1;stats:2,1,1,0;retained:kept;post-close:1;",
        "writes_logger_output_and_shuts_worker_down":"stream-visible:1;flush-failures:0;delivered:1;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(), (name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual three original async logging cases: FIFO drain, failure barrier, closed admission, visible stream")
if __name__=="__main__":
    main()
