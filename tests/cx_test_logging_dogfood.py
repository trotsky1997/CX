"""Exercise original CX logging tests, independently checking emitted record traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-logging-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original logging project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(6,0,0)
    expected={
        "structured_delivery":"filtered:0;delivered:1;events:1;category:jobs;body:completed;fields:2;request:req-17;",
        "sink_failure_is_reported":"delivery:2,1;failures:1;sinks:1,2;",
        "context_snapshot_owns_and_overlays_fields":"original:original;overlay:replacement;category:jobs;delivery:1;",
        "scoped_snapshot_restores_previous_context":"inner:inner;restored:outer;cleared:1;owned:inner;",
        "redaction_preserves_original_and_drops_secrets":"redacted:[redacted message];fields:email=[redacted],action;public:visible;count:2;",
        "redaction_rejects_invalid_configuration":"rejected:1,1,1;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(), (name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual six original logging cases: filter, delivery, sink failure, owned context, restoration and redaction")
if __name__=="__main__":
    main()
