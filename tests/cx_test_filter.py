"""Observe actual optional regex-filtered parallel report and fail-fast child outcomes."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    def run(mode,code):
        child=subprocess.run([runner,mode],capture_output=True,text=True,timeout=20)
        assert child.returncode==code,(child.returncode,child.stdout,child.stderr)
        print("actual child",mode,child.returncode,child.stdout)
        return json.loads(child.stdout)
    result=run("--parallel",0)
    assert (result["selected"],result["repeat"],result["passed"],result["failed"])==(2,2,4,0)
    tests=result["tests"]
    assert [(r["info"]["name"],r["repetition"]) for r in tests]==[("alpha",0),("alpha",1),("beta",0),("beta",1)]
    assert all(r["setup_completed"] and r["body_completed"] and r["teardown_completed"] for r in tests)
    assert sum(e["expression"]=="two jobs entered" and e["passed"] for r in tests for e in r["events"])==2
    assert sum(e["expression"]=="worker bound" and e["passed"] for r in tests for e in r["events"])==4
    for mode in ("--serial-fail-fast","--parallel-fail-fast"):
        fast=run(mode,1)
        assert (fast["selected"],fast["repeat"],fast["failed"],fast["passed"])==(2,2,1,0)
        r,=fast["tests"]
        assert r["info"]["name"]=="alpha" and r["repetition"]==0 and r["teardown_completed"]
        assert [(e["expression"],e["passed"]) for e in r["events"]]==[("worker bound",True),("expected first failure",False)]
        assert r["events"][1]["message"]=="stop later jobs"
    print("actual regex inclusion/tag exclusion, bounded overlapping jobs, deterministic repeated report and serial/parallel fail-fast verified")
if __name__=="__main__":
    main()
