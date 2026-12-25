"""Exercise original GPUI State native package and independent actual local lifecycle traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-gpui-state-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual original GPUI State project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(5,0,0)
    expected={
        "update_notifies_and_subscription_reset_stops_callbacks":"observed:7;count:1;current:9;subscription:0;",
        "queued_updates_are_applied_in_order":"queue:1,2;current:2;",
        "entity_tree_owns_hierarchy_and_rejects_invalid_lifetimes":"before:3;after:1;removed:1,1;",
        "owned_view_update_notifies_and_context_listener_updates_model":"value:5;event:3;wakes:2;needs-frame:1;",
        "dispatcher_rejects_work_after_close_and_drains_accepted_work":"drained:1;value:11;pending:0;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(),(name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original five GPUI state cases: notification/reset, FIFO, hierarchy, view context and dispatcher")
if __name__=="__main__":
    main()
