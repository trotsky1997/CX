"""Actual imported structured errors, reconfiguration and owning operation context."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-logging-context-error-scope-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual structured log module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"])
    assert b"synthetic-sensitive" not in physical
    events=[json.loads(line) for line in physical.splitlines()]
    assert len(events)==5 and [e["sequence"] for e in events]==[1,2,3,4,1]
    def fields(e):
        return {f["name"]:(f["type"],f["value"]) for f in e["fields"]}
    for expected,e in zip(("a","z"),events[:2]):
        assert e["category"]=="errors" and e["level"]=="error" and e["message"]=="[REDACTED]"
        f=fields(e)
        assert f["error.path"]==("string",expected)
        assert f["error.context.0.byte_offset"]==("uint64",17)
        assert f["error.code"]==("string","[REDACTED]") and f["Token"]==("string","[REDACTED]")
        assert f["error.context.truncated"]==("bool",False) and f["job"]==("uint64",42)
    start,finish,rebound=events[2:]
    assert start["message"]==finish["message"]=="operation" and start["category"]==finish["category"]==rebound["category"]=="operation"
    assert fields(start)["scope_event"]==("string","start")
    assert fields(finish)["scope_event"]==("string","finish")
    assert fields(finish)["status"]==("string","cancelled") and fields(finish)["duration_ns"]==("uint64",42)
    assert all(fields(e)["job"]==("uint64",42) for e in (start,finish,rebound))
    assert rebound["message"]=="rebound snapshot"
    print("actual redacted structured errors a,z byte_offset17, reconfigured scope start/cancel42ns and rebound context")
if __name__=="__main__":
    main()
