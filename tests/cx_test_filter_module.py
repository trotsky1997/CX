"""Build/run a genuine module-only optional Filter package consumer."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-test-filter-module-test","--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=300)
    print("actual module filter consumer",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout); assert doc["passed"]==2
    rows={r["info"]["name"]:r for r in doc["unitRunners"]["cx-native-test-filter-module-test/unit"]["report"]["tests"]}
    positive=rows["selection"]
    assert all(e["passed"] for e in positive["events"])
    assert [e["expression"] for e in positive["events"]]==["actual imported literal and regex selection","actual filtered invocation count"]
    nested=json.loads(positive["output"]["stdout"])
    assert (nested["selected"],nested["repeat"],nested["passed"])==(2,2,4)
    assert [(r["info"]["name"],r["repetition"]) for r in nested["tests"]]==[("a.*",0),("alpha",0),("a.*",1),("alpha",1)]
    assert all(r["events"][0]["passed"] and r["events"][0]["expression"]=="selected body executed" for r in nested["tests"])
    bad=rows["invalid"]
    assert all(e["passed"] for e in bad["events"])
    assert [e["expression"] for e in bad["events"]]==["actual malformed regex diagnostic","exact failing rule index","actual filtered invocation count"]
    nested=json.loads(bad["output"]["stdout"])
    assert nested["selected"]==0 and nested["tests"]==[] and nested["passed"]==0
    print("actual optional module literal/regex selection and malformed diagnostic passed with genuine nested results")
if __name__=="__main__":
    main()
