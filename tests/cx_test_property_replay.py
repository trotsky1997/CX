"""Check actual independent standalone property executions and callback traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.runner.resolve(strict=True)),"--tag","property","--format","json"]
    results=[]
    for _ in range(2):
        run=subprocess.run(cmd,capture_output=True,text=True,timeout=20)
        assert run.returncode==1,(run.stdout,run.stderr)
        print("actual child exit",run.returncode,run.stdout)
        report=json.loads(run.stdout)
        assert (report["selected"],report["passed"],report["failed"],report["skipped"])==(2,1,1,0)
        rows={r["info"]["name"]:r for r in report["tests"]}
        success=rows["generated"]
        fail=rows["shrinking"]
        st=success["output"]["stdout"].split(";")[:-1]
        ft=fail["output"]["stdout"].split(";")[:-1]
        assert len(st)==10 and len(ft)==15
        for i in range(5):
            _,idx,value=st[i*2].split(":")
            assert int(idx)==i and 0<=int(value)<17 and st[i*2+1]=="test:"+value
        for i in range(3):
            _,idx,value=ft[i*2].split(":")
            assert int(idx)==i and ft[i*2+1]=="test:"+value
        n=int(ft[4].split(":")[-1]); assert 30<=n<50
        # Every proposed 0 passes; only still-failing n-1 is retained.
        assert ft[6:]==[f"shrink:{n}","test:0",f"test:{n-1}",
                        f"shrink:{n-1}","test:0",f"test:{n-2}",
                        f"shrink:{n-2}","test:0",f"describe:{n-2}"]
        ev=fail["events"]; assert len(ev)==1 and not ev[0]["passed"] and not ev[0]["fatal"]
        assert ev[0]["source"]["line"]==52 and ev[0]["source"]["column"]==6
        assert ev[0]["expression"]=="property" and ev[0]["message"]==f"seed=2026 trial=2 shrink_attempts=5 counterexample={n-2}"
        assert len(success["events"])==1 and success["events"][0]["passed"]
        results.append((st,ft,ev[0]["message"]))
    assert results[0]==results[1]
    print("two independent child traces identical; actual first failing trial, accepted/rejected shrinks, attempt cap and source-backed assertion verified")
if __name__=="__main__":
    main()
