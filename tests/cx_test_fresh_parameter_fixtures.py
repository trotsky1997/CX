"""Instrument fresh actual ordinary and scoped parameterized fixture lifetimes."""
import argparse
import json
from pathlib import Path
import re
import subprocess


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    def call(args,status):
        run=subprocess.run([program,*args],capture_output=True,text=True,timeout=30)
        assert run.returncode==status,(run.stdout,run.stderr)
        print("actual",args,"exit",status,run.stdout)
        return run.stdout
    trace,text=call(["--fixture-snapshot"],1).split("---JSON---\n",1)
    assert "fixture-counts=14,14,0" in trace
    report=json.loads(text)
    assert (report["selected"],report["repeat"],report["passed"],report["failed"],report["skipped"])==(8,2,4,8,4)
    rows=report["tests"]
    assert len(rows)==16
    instances=[]
    identities={}
    for row in rows:
        info=row["info"]; identities.setdefault(info["id"],[]).append(row["repetition"])
        assert info["source"]["line"]>0
        name=info["name"]; output=row["output"]["stdout"]
        if name=="construction-exception":
            assert output=="factory-throw;" and not row["setup_started"] and not row["teardown_started"]
            assert row["events"][0]["kind"]=="exception" and row["events"][0]["phase"]=="construction"
            continue
        instance=re.match(r"instance=([0-9]+);construct;setup;",output)
        assert instance and output.endswith("teardown;destroy;")
        instances.append(int(instance.group(1)))
        if name=="setup-skip":
            assert row["status"]=="skipped" and "body;" not in output
            assert not row["setup_completed"] and not row["body_started"] and row["teardown_completed"]
        elif name=="body-exception":
            assert row["status"]=="failed" and not row["body_completed"] and row["teardown_completed"]
            assert row["events"][-1]["phase"]=="body" and row["events"][-1]["kind"]=="exception"
        elif name=="teardown-failure":
            assert row["status"]=="failed" and row["body_completed"] and not row["teardown_completed"]
            assert row["events"][-1]["phase"]=="teardown" and row["events"][-1]["fatal"]
        elif info["suite"]=="parameter":
            key,value,status=next((k,v,s) for k,v,s in [("pass / 42",42,"passed"),("skip / 43",43,"skipped"),("fail / 44",44,"failed")] if name.endswith(k))
            assert f"body;param={value};" in output and row["status"]==status
            assert row["teardown_completed"] and "param" in info["tags"]
            if status=="failed":
                assert "scoped body failure" in row["events"][-2]["message"]
                assert "scoped cleanup failure" in row["events"][-1]["message"]
        else:
            assert row["status"]=="passed" and row["setup_completed"] and row["body_completed"] and row["teardown_completed"]
    assert len(instances)==14 and len(set(instances))==14
    assert len(identities)==8 and all(reps==[0,1] for reps in identities.values())
    selected=json.loads(call(["--tag","param","--format","json"],1))
    assert (selected["selected"],selected["passed"],selected["failed"],selected["skipped"])==(3,1,1,1)
    assert all(row["info"]["suite"]=="parameter" for row in selected["tests"])
    print("actual fresh distinct fixture instances across repeat, phase failure/skip cleanup, owned named move-only parameter cases and CLI selection verified")

if __name__=="__main__":
    main()
