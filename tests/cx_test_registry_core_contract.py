"""Instrument genuine registry declarations and real runner CLI outcomes."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    def call(args,status):
        run=subprocess.run([program,*args],capture_output=True,text=True,timeout=20)
        assert run.returncode==status,(run.stdout,run.stderr)
        print("actual",args,"exit",status,run.stdout)
        return json.loads(run.stdout)
    actual=call(["--fixture-snapshot"],1)
    assert (actual["selected"],actual["passed"],actual["failed"],actual["skipped"],actual["exit_code"])==(5,1,3,1,1)
    rows={r["info"]["id"]:r for r in actual["tests"]}
    assert set(rows)=={"suite%2Fpath/pass%20c%25","suite%2Fpath/nonfatal%20a%20%25","suite%2Fpath/fatal",
                      "suite%2Fpath/uncaught","suite%2Fpath/skip"}
    assert all(r["info"]["source"]["line"]>0 and r["teardown_completed"] for r in rows.values())
    passing=rows["suite%2Fpath/pass%20c%25"]
    assert len(passing["events"])==3 and all(e["passed"] and e["source"]["line"]>0 for e in passing["events"])
    assert passing["events"][0]["expression"]=="++times==1"
    nonfatal=rows["suite%2Fpath/nonfatal%20a%20%25"]
    assert nonfatal["info"]["tags"]==["fast","literal.*"]
    assert nonfatal["body_completed"] and len(nonfatal["events"])==2
    assert all(not e["fatal"] and not e["passed"] and e["source"]["line"]>0 for e in nonfatal["events"])
    assert "predicate exception" in nonfatal["events"][1]["message"]
    assert nonfatal["output"]["stdout"]=="after-false;after-throwing-check"
    fatal=rows["suite%2Fpath/fatal"]
    assert fatal["events"][0]["fatal"] and not fatal["body_completed"] and not fatal["output"]["stdout"]
    uncaught=rows["suite%2Fpath/uncaught"]["events"][0]
    assert uncaught["kind"]=="exception" and "uncaught body" in uncaught["message"]
    assert uncaught["source"] is None or (not uncaught["source"]["file"] and uncaught["source"]["line"]==0)
    assert rows["suite%2Fpath/skip"]["events"][0]["kind"]=="skip"
    listed=call(["--list","--format","json"],0)
    assert set(listed["ids"])==set(rows)
    exact=call(["--id","suite%2Fpath/pass%20c%25","--format","json"],0)
    assert exact["passed"]==1 and exact["tests"][0]["output"]["stdout"]=="actual-pass"
    tag=call(["--tag","literal.*","--format","json"],1)
    assert tag["selected"]==1 and tag["tests"][0]["info"]["id"]=="suite%2Fpath/nonfatal%20a%20%25"
    blocked=call(["--fixture-invalid"],2)
    assert blocked["tests"]==[] and len(blocked["registration_issues"])==3
    messages=[item["message"] for item in blocked["registration_issues"]]
    assert any("duplicate test id" in m for m in messages)
    assert any("tags must be nonempty" in m for m in messages)
    assert any("id must equal stable_id" in m for m in messages)
    duplicate=next(item for item in blocked["registration_issues"] if "duplicate test id" in item["message"])
    assert duplicate["info"]["source"]["line"]>0 and duplicate["previous_source"]["line"]>0
    print("actual registry/static declaration/tags/encoded IDs/source, assertion/exception/skip and exit0/1/2 and invalid preflight verified")

if __name__=="__main__":
    main()
