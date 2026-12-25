"""Actual JSONL aggregate shard metadata via public test runner."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-test-jsonl-shards-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual jsonl-shards module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    assert physical.startswith("JSON-BEGIN\n")
    encoded,rest=physical.removeprefix("JSON-BEGIN\n").split("JSONL-BEGIN\n",1)
    jsonl,plain=rest.split("PLAIN-BEGIN\n",1)
    original=json.loads(encoded)
    records=[json.loads(line) for line in jsonl.splitlines()]
    plain_records=[json.loads(line) for line in plain.splitlines()]
    assert original["exit_code"]==2 and original["cancelled"] and original["failed"]==1 and original["passed"]==2
    shards=[record for record in records if record["type"]=="shard"]
    assert len(shards)==4 and [s["shard_index"] for s in shards]==list(range(4))
    assert [{k:v for k,v in s.items() if k not in ("type","shard_index")} for s in shards]==original["shards"]
    assert [(s["test_begin"],s["test_count"]) for s in shards]==[(0,2),(2,1),(3,0),(3,0)]
    assert shards[0]["label"]==shards[1]["label"]=='shared "label"\n'
    assert shards[0]["seed"]==0 and shards[1]["seed"]==5 and shards[2]["seed"]==77 and shards[2]["cancelled"]
    assert "seed" not in shards[3] and "cancelled" not in shards[3]
    assert records[-5:-1]==shards and records[-1]["type"]=="run" and records[-1]["exit_code"]==2
    assert [r for r in records if r["type"]!="shard"]==plain_records
    tests=[r for r in records if r["type"]=="test"]
    assert [t["test_index"] for t in tests]==[0,1,2]
    assert all(t["info"]["id"]=="shard/same" for t in tests)
    assert [t["repetition"] for t in tests]==[0,1,0]
    assert [t["status"] for t in tests]==["passed","passed","failed"]
    events=[r for r in records if r["type"]=="event"]
    assert [(e["test_index"],e["event_index"],e["passed"]) for e in events]==[(0,0,True),(1,0,True),(2,0,False)]
    assert len([r for r in records if r["type"]=="registration_issue"])==1
    print("actual JSONL four shard ordinals/ranges match JSON including duplicate label, seed0, empty cancel/registration, unchanged raw test/event rows and run summary")
if __name__=="__main__":
    main()
