"""Actual TAP registration coordinates via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess
import yaml

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-tap-registration-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual tap-registration module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    assert physical.startswith("TAP-BEGIN\n")
    tap,rest=physical.removeprefix("TAP-BEGIN\n").split("JSON-BEGIN\n",1)
    encoded,lines=rest.split("JSONL-BEGIN\n",1)
    original=json.loads(encoded)
    actual=[json.loads(line) for line in lines.splitlines()]
    assert original["exit_code"]==2 and original["tests"]==[] and original["registration_issues"]
    issues=original["registration_issues"]
    assert len(issues)==3 and [x["type"] for x in actual]==["registration_issue"]*3+["run"]
    assert actual[-1]["exit_code"]==2
    assert [{k:v for k,v in x.items() if k!="type"} for x in actual[:-1]]==issues
    assert tap.splitlines()[:2]==["TAP version 13","1..3"]
    assert [line for line in tap.splitlines() if line.startswith("not ok")]==[
        "not ok 1 - registration","not ok 2 - registration","not ok 3 - registration"]
    # Parse each actual diagnostic block directly rather than inferring from JSON.
    import re
    blocks=re.findall(r"(?ms)^  ---\n(.*?)^  \.\.\.\n",tap)
    parsed=[yaml.safe_load(block) for block in blocks]
    assert len(parsed)==3
    for diag,issue in zip(parsed[:2],issues[:2]):
        assert (diag["id"],diag["suite"],diag["name"],diag["message"])==(issue["info"]["id"],issue["info"]["suite"],issue["info"]["name"],issue["message"])
        assert diag["source"]==issue["info"]["source"]
        assert diag["previous_source"]==issue["previous_source"]
        assert diag["source"]["line"]>diag["previous_source"]["line"]>0
    last=parsed[2]
    assert last["source"]==issues[2]["info"]["source"] and "previous_source" not in last
    assert last["name"]=="x"*1023+"...[truncated]"
    assert last["id"].endswith("...[truncated]") and last["suite"]=="suite/c"
    assert all("#" not in line for line in tap.splitlines() if line.startswith("not ok"))
    print("actual TAP registration points3, safe YAML current/previous sources equal JSON/JSONL, bounded UTF-8, no prior source for invalid tag")
if __name__=="__main__":
    main()
