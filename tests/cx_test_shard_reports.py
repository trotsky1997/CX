"""Instrument actual aggregate RunResult across ordinary views."""
import argparse
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    run=subprocess.run([str(args.runner.resolve(strict=True)),"--fixture-snapshot"],
                       capture_output=True,text=True,timeout=20)
    assert run.returncode==2,(run.stdout,run.stderr)
    print("actual shard aggregate exit",run.returncode,run.stdout)
    _,text=run.stdout.split("---JSON---\n",1)
    text,human=text.split("---HUMAN---\n",1)
    human,junit=human.split("---JUNIT---\n",1)
    junit,grouped=junit.split("---JUNIT-SUITES---\n",1)
    grouped,tap=grouped.split("---TAP---\n",1)
    doc=json.loads(text)
    assert doc["cancelled"] and doc["exit_code"]==2 and not doc["ok"]
    assert (doc["passed"],doc["failed"],doc["skipped"])==(2,1,0)
    assert len(doc["registration_issues"])==1
    assert [s["label"] for s in doc["shards"]]==["shared","shared","cancel","registration"]
    assert [(s["test_begin"],s["test_count"]) for s in doc["shards"]]==[(0,1),(1,1),(2,1),(3,0)]
    assert doc["shards"][2]["cancelled"]
    rows=doc["tests"]
    assert len(rows)==3 and all(row["info"]["id"]=="shard/same" and row["repetition"]==0 for row in rows)
    assert [row["status"] for row in rows]==["passed","failed","passed"]
    assert [row["output"]["stdout"] for row in rows]==["pass-shard","fail-shard","cancel-shard"]
    assert "Run cancelled" in human and "2 passed, 1 failed, 0 skipped" in human
    for fmt,xml in (("junit",junit),("junit-suites",grouped)):
        tree=ET.fromstring(xml)
        cases=tree.findall(".//testcase")
        assert len(cases)==5
        by_name={case.get("name"):case for case in cases}
        assert len(by_name)==5 and "cancelled" in by_name
        for index,row in enumerate(rows):
            case=by_name[f"shard/same#0@shard{index}"]
            assert case.get("classname")=="shard"
            assert case.findtext("system-out")==row["output"]["stdout"]
            assert (case.find("failure") is not None)==(row["status"]=="failed")
            assert row["setup_completed"] and row["teardown_completed"]
            assert any(e["source"]["line"]>0 for e in row["events"])
        assert "unlaunched" not in xml
    assert "1..5" in tap and "cancelled" in tap and "registration" in tap.lower()
    print("actual ordered shards preserve duplicate raw IDs/local reps and cancellation/registration; distinct JUnit names and truthful reports")

if __name__=="__main__":
    main()
