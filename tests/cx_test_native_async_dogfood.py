"""Execute the existing registered native Core Async test project, not a surrogate."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-async-tests","--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=220)
    print("actual original async project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    expected={"channel_zero_capacity_and_fifo_bounds":"fifo:10,20,30;full:1;eof:1;",
              "channel_clone_and_close_ownership":"owned:101,202;moved:1;closed:1;",
              "channel_stop_token_cancellation":"rx-cancel:1;tx-cancel:1;preserved:1;",
              "jthread_group_stop_ownership":"consumed:20;sum:210;worker-stopped:1;closed:1;",
              "task_coroutine_lifecycle_and_errors":"task-value:42;borrowed-complete:1;error:task failed;misuse:111;"}
    assert (doc["passed"],doc["failed"],doc["skipped"])==(5,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"]["cx-native-async-tests/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["output"]["stdout"]==trace
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original five registered Core Async cases verified channel bounds/ownership/cancellation, joined worker counts and Task result/error trace")
if __name__=="__main__":
    main()
