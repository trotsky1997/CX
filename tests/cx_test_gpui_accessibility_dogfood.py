"""Exercise original native GPUI accessibility non-platform semantics and real report traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-gpui-accessibility-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=220)
    print("actual original GPUI accessibility",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(6,0,0)
    expected={
        "tree_invariants_queries_and_rollback":"rollback:4:3;hits:3,2;",
        "builds_element_tree_snapshot_with_roles_and_pruning":"snapshot:7:7;label:Settings;checked:1;locked:0;",
        "rejects_invalid_element_accessibility_metadata":"invalid;invalid;invalid;invalid;",
        "focus_navigation_without_platform_session":"focus:3,4;rejected:2;rejected:5;rejected:6;rejected:999;",
        "dispatches_semantic_actions_and_value_changes":"action:1,1;value:Ada Lovelace;focus:fallback-btn;rejected:2;rejected:3;rejected:5;rejected:6;rejected:3;rejected:2;",
        "key_activation_and_stale_tree_rejection":"keys:2;rejected:2;rejected:2;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(), (name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual six accessibility model cases: rollback, snapshot, metadata errors, focus, value routing and key events")
if __name__=="__main__":
    main()
