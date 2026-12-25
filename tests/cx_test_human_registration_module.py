"""Actual human registration coordinates via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess
import re

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-human-registration-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual human-registration module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    assert physical.startswith("HUMAN-BEGIN\n")
    human,encoded=physical.removeprefix("HUMAN-BEGIN\n").split("JSON-BEGIN\n",1)
    original=json.loads(encoded)
    issues=original["registration_issues"]
    assert original["exit_code"]==2 and original["tests"]==[] and len(issues)==3
    lines=human.splitlines()
    assert len([line for line in lines if line.startswith("registration: ")])==3
    quoted=r'("(?:[^"\\]|\\.)*")'
    entry=re.compile(r"registration: id="+quoted+r" suite="+quoted+r" name="+quoted+r" message="+quoted)
    location=re.compile(r"  (source|previous source): file="+quoted+r" line=(\d+) column=(\d+) function="+quoted)
    cursor=0
    for issue in issues:
        match=entry.fullmatch(lines[cursor]); assert match
        assert [json.loads(x) for x in match.groups()]==[issue["info"]["id"],issue["info"]["suite"],issue["info"]["name"],issue["message"]]
        cursor+=1
        for label,source in (("source",issue["info"]["source"]),("previous source",issue["previous_source"])):
            if not any(source.values()): continue
            loc=location.fullmatch(lines[cursor]); assert loc
            key,file,line,column,function=loc.groups()
            assert key==label and json.loads(file)==source["file"] and int(line)==source["line"] and int(column)==source["column"]
            expected=source["function"] if len(source["function"].encode())<=1024 else "x"*1023+"...[truncated]"
            assert json.loads(function)==expected
            cursor+=1
    assert len(lines[cursor:])==2 and lines[-1]=="0 passed, 0 failed, 0 skipped"
    assert r"\u2028" in human and r"\u0085" in human and r"\u000a" in human
    print("actual human registration display: three one-line identities, two true prior declarations, escaped controls and bounded UTF-8, unchanged totals")
if __name__=="__main__":
    main()
