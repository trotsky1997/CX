"""Genuine original core example via native runner and standalone original entry."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-test-core-example"
    args=[str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"]
    r=subprocess.run(args,cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual original core example",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(2,0,0)
    unit=d["unitRunners"][name+"/unit"]
    rows=unit["report"]["tests"]
    assert (unit["report"]["passed"],unit["report"]["repeat"])==(4,2)
    assert len(rows)==4
    assert [t["info"]["name"] for t in rows]==["one evaluation","fresh counter"]*2
    assert [t["repetition"] for t in rows]==[0,0,1,1]
    for t in rows:
        assert t["status"]=="passed" and t["body_completed"] and t["teardown_completed"]
        assert all(e["passed"] and e["source"]["line"]>0 for e in t["events"])
        if t["info"]["name"]=="one evaluation":
            assert bytes(t["output"]["stdout_bytes"])==b"evaluations=1"
            assert len(t["events"])==2
        else:
            assert bytes(t["output"]["stdout_bytes"])==b"initial=0;setup=41;body=42;teardown=42"
            assert [e["phase"] for e in t["events"]]==["setup","body","body","teardown"]
    assert rows[0]["info"]["id"]==rows[2]["info"]["id"] and rows[1]["info"]["id"]==rows[3]["info"]["id"]
    exe=Path(unit["program"]).resolve(strict=True)
    assert exe.is_relative_to(a.workspace.resolve(strict=True))
    standalone=subprocess.run([str(exe)],cwd=a.workspace,capture_output=True,text=True,timeout=20)
    print("actual original no-arguments entry",standalone.returncode,standalone.stdout,standalone.stderr,flush=True)
    assert standalone.returncode==0 and standalone.stdout.endswith("4 passed, 0 failed, 0 skipped\n")
    assert standalone.stdout.count("evaluations=1")==2
    assert standalone.stdout.count("initial=0;setup=41;body=42;teardown=42")==2
    print("original standalone/basic native fixture one-evaluation and fresh repeat lifecycle")
if __name__=="__main__":
    main()
