"""Instrument real runner CLI seed/budget and two active cooperatively stopped workers."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    def run(args, code):
        child=subprocess.run([runner,*args],capture_output=True,text=True,timeout=20)
        assert child.returncode==code,(child.returncode,child.stdout,child.stderr)
        print("actual child",args,child.returncode,child.stdout)
        return json.loads(child.stdout)
    args=["--tag","budget","--seed","0","--repeat","2","--format","json","--max-invocations"]
    limit=run(args+["5"],2)
    assert limit["selected"]==3 and limit["repeat"]==2 and limit["seed"]==0
    assert not limit["tests"] and limit["passed"]==0
    assert "configured limit" in limit["error"]
    traces=[]
    for _ in range(2):
        exact=run(args+["6"],0)
        assert (exact["selected"],exact["repeat"],exact["seed"],exact["passed"])==(3,2,0,6)
        assert len(exact["tests"])==6
        trace=[]
        for r in exact["tests"]:
            name=r["info"]["name"]
            assert r["output"]["stdout"]==f"ran:{name};"
            event,=r["events"]; assert event["passed"] and event["expression"]=="body executed"
            trace.append((r["info"]["id"],r["repetition"],r["output"]["stdout"]))
        assert len({(id,rep) for id,rep,_ in trace})==6
        traces.append(trace)
    assert traces[0]==traces[1]
    stopped=run(["--parallel-cooperative"],2)
    assert stopped["cancelled"] and stopped["selected"]==4 and stopped["passed"]==2
    assert [r["info"]["name"] for r in stopped["tests"]]==["a","b"]
    for r,expression in zip(stopped["tests"],["requester observed stop","peer observed stop"]):
        assert r["body_completed"] and r["teardown_completed"]
        assert [e["expression"] for e in r["events"]]==["two workers entered",expression]
        assert all(e["passed"] for e in r["events"])
    print("actual deterministic seed replay, budget before body, exact limit and two joined interrupted workers verified")
if __name__=="__main__":
    main()
