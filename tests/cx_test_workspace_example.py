"""Use the actual selected workspace-native example with its real cx-test dependency."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    command=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-test-example","--json","-j1"]
    def invoke(extra,expected):
        child=subprocess.run([*command,*extra],cwd=args.workspace,capture_output=True,text=True,timeout=180)
        print("actual workspace example",extra,child.returncode,child.stdout,child.stderr,flush=True)
        assert child.returncode==expected,(child.stdout,child.stderr)
        report=json.loads(child.stdout)
        row=report["unitRunners"]["cx-test-example/unit"]
        return report,row["report"]
    report,inner=invoke([],0)
    assert (report["passed"],report["failed"],report["skipped"])==(1,0,0)
    r,=inner["tests"]
    assert r["info"]["id"].endswith("/passes")
    assert r["output"]["stdout"]=="setup;body;teardown;"
    assert len(r["events"])==3 and all(e["passed"] for e in r["events"])
    repeated,inner=invoke(["--repeat","2"],0)
    assert repeated["passed"]==1 and repeated["registeredInvocations"]["passed"]==2 and len(inner["tests"])==2
    assert [r["repetition"] for r in inner["tests"]]==[0,1]
    for r in inner["tests"]:
        assert r["output"]["stdout"]=="setup;body;teardown;"
        assert r["setup_completed"] and r["teardown_completed"] and all(e["passed"] for e in r["events"])
    report,inner=invoke(["--filter","fails"],1)
    assert report["failed"]==1
    r,=inner["tests"]
    assert r["status"]=="failed" and r["output"]["stdout"]=="after-check;"
    assert [(e["passed"],e["fatal"]) for e in r["events"]]==[(False,False),(False,True)]
    assert all(e["source"]["line"]>0 for e in r["events"])
    report,inner=invoke(["--case","cx-test-example/unit/arithmetic/skips"],0)
    assert report["skipped"]==1 and inner["skipped"]==1
    r,=inner["tests"]
    assert r["status"]=="skipped" and r["events"][0]["kind"]=="skip"
    assert r["events"][0]["message"]=="optional local fixture was not configured"
    print("actual workspace dependency, native defaults, repeated fresh fixture, failure/skip routing and source events verified")
if __name__=="__main__":
    main()
