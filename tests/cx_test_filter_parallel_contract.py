"""Actual composed imported Filter/ParallelRunner selection, budget, stop and fail-fast."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-filter-parallel-contract"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual composed modules",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(2,0,0)
    cases={t["info"]["name"]:t for t in d["unitRunners"][name+"/unit"]["report"]["tests"]}
    def nested(name):
        case=cases[name]
        assert case["body_completed"] and case["teardown_completed"] and case["status"]=="passed"
        assert case["events"] and all(e["passed"] and e["source"]["line"]>0 for e in case["events"])
        lines=bytes(case["output"]["stdout_bytes"]).splitlines()
        return lines[0],[json.loads(line) for line in lines[1:] if line]
    head,(reject,first,second,serial)=nested("selection_budget")
    assert head==b"calls=12;excluded=0"
    assert (reject["exit_code"],reject["selected"],reject["repeat"],reject["seed"])==(2,2,2,0) and not reject["tests"]
    def identities(run):
        assert (run["passed"],run["selected"],run["repeat"],run["seed"])==(4,2,2,0)
        rows=run["tests"]
        assert all(t["body_completed"] and t["teardown_completed"] and t["status"]=="passed" for t in rows)
        assert all(t["events"][0]["passed"] and t["events"][0]["source"]["line"]>0 for t in rows)
        assert {t["info"]["name"] for t in rows}=={"alpha-1","alpha-2"}
        return [(t["info"]["id"],t["repetition"]) for t in rows]
    assert identities(first)==identities(second)
    assert set(identities(first))==set(identities(serial))
    head,(cancelled,serial,parallel)=nested("cancellation_fail_fast")
    assert head==b"entered=2;departed=2;late=0;later=0"
    assert cancelled["cancelled"] and cancelled["exit_code"]==2 and cancelled["selected"]==4 and cancelled["passed"]==2
    assert [t["info"]["name"] for t in cancelled["tests"]]==["a","b"]
    assert [e["expression"] for e in cancelled["tests"][0]["events"]]==["two workers entered","stop requested","requester sees stop"]
    assert [e["expression"] for e in cancelled["tests"][1]["events"]]==["two workers entered","peer sees stop"]
    assert all(t["teardown_completed"] and all(e["passed"] for e in t["events"]) for t in cancelled["tests"])
    for run in (serial,parallel):
        assert run["failed"]==1 and run["exit_code"]==1 and len(run["tests"])==1
        assert run["tests"][0]["info"]["name"]=="a" and run["tests"][0]["events"][0]["expression"]=="expected failure"
    print("actual public modules filter→seed/repeat/budget, two joined cooperative stops and fail-fast")
if __name__=="__main__":
    main()
