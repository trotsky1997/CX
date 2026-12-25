"""Actual named-property selection with independently executed native runners."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    def run(*selection):
        child=subprocess.run([runner,*selection,"--format","json"],capture_output=True,text=True,timeout=20)
        print("actual child",selection,child.returncode,child.stdout)
        assert child.returncode==1
        return json.loads(child.stdout)
    both=run("--tag","named-properties","--repeat","2")
    assert (both["selected"],both["repeat"],both["failed"],len(both["tests"]))==(2,2,4,4)
    observed={}
    for r in both["tests"]:
        name=r["info"]["name"].rsplit(":",1)[-1]
        assert name in ("alpha","omega")
        parameter=31 if name=="alpha" else 7
        trace=r["output"]["stdout"].split(";")[:-1]
        assert trace[0]==f"input:{parameter}"
        initial=int(trace[1].split(":")[1]); assert 30<=initial<30+parameter
        assert trace[2:]==[f"predicate:{parameter}:{initial}",f"shrink:{initial}",
                           f"predicate:{parameter}:0",f"predicate:{parameter}:{initial-1}",f"describe:{initial-1}"]
        event,=r["events"]; assert not event["passed"] and not event["fatal"] and event["source"]["line"]>0
        seed=int(event["message"].split()[0].split("=")[1])
        assert event["message"]==f"seed={seed} trial=0 shrink_attempts=2 counterexample={initial-1}"
        actual=(r["info"]["id"],seed,trace,event["message"])
        if name in observed: assert observed[name]==actual
        else: observed[name]=actual
    assert observed["alpha"][1]!=observed["omega"][1]
    only=run("--id",observed["omega"][0])
    assert only["selected"]==1 and only["failed"]==1
    r,=only["tests"]
    assert r["info"]["id"]==observed["omega"][0]
    assert r["output"]["stdout"].split(";")[:-1]==observed["omega"][2]
    assert r["events"][0]["message"]==observed["omega"][3]
    print("actual per-case ownership, distinct seeds, candidate traces, repeat and exact filtered replay verified")
if __name__=="__main__":
    main()
