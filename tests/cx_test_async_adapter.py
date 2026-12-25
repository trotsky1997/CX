"""Assert actual suspended coroutine lifetimes and Context outcome events."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    def run(mode,expected):
        child=subprocess.run([runner,mode],capture_output=True,text=True,timeout=20)
        print("actual child",mode,child.returncode,child.stdout)
        assert child.returncode==expected,(child.stdout,child.stderr)
        return json.loads(child.stdout)
    normal=run("--async-probe",1)
    assert (normal["selected"],normal["passed"],normal["failed"])==(3,1,2)
    rows={r["info"]["name"]:r for r in normal["tests"]}
    for name,message,trace in [("success","","start;complete;destroy;after;"),
                               ("budget","async callback budget exhausted","start;callback;destroy;after;"),
                               ("timeout","async task timed out","start;destroy;after;")]:
        r=rows[name]; event,=r["events"]
        assert event["passed"]==(name=="success") and event["message"]==message
        assert event["source"]["line"]==42 and event["source"]["column"]==7 and event["phase"]=="body"
        assert r["output"]["stdout"]==trace and r["teardown_completed"]
    cancel=run("--async-cancel",2)
    assert cancel["selected"]==2 and cancel["cancelled"] and cancel["failed"]==1
    r,=cancel["tests"]; assert r["info"]["name"]=="cancel" and r["teardown_completed"]
    event,=r["events"]
    assert event["message"]=="async task cancelled" and not event["passed"]
    assert r["output"]["stdout"]=="start;callback;stop-request;destroy;after;"
    print("actual completion, exact callback budget, deadline and cooperative stop destroy task guard before returning")
if __name__=="__main__":
    main()
