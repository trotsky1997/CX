"""Instrument actual generic matcher test records through real JSON Lines runner."""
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
        return run.stdout
    def parse(lines):
        assert lines.endswith("\n")
        records=[json.loads(line) for line in lines.splitlines()]
        assert records[-1]["type"]=="run"
        tests=[r for r in records if r["type"]=="test"]
        expected_sequence=[]
        grouped={}
        for record in records[:-1]:
            if record["type"]=="test":
                index=record["test_index"]; grouped[index]=[]
                expected_sequence.append("test")
            else:
                assert record["type"]=="event" and record["test_index"]==index
                assert record["event_index"]==len(grouped[index])
                grouped[index].append(record)
        assert [row["info"]["name"] for row in tests]==["a-pass","b-fail","c-skip"]
        assert (records[-1]["passed"],records[-1]["failed"],records[-1]["skipped"])==(1,1,1)
        assert len(grouped[0])==4 and all(e["passed"] for e in grouped[0])
        assert [e["expression"] for e in grouped[0]]==["owned-list","equal","contains","near-relative"]
        failed=grouped[1]
        assert [e["expression"] for e in failed]==["range-check","contains-check","fatal-equal"]
        assert "index 1" in failed[0]["message"] and "7" in failed[1]["message"] and "right\nvalue" in failed[2]["message"]
        assert [e["fatal"] for e in failed]==[False,False,True]
        assert all(not e["passed"] for e in failed)
        assert tests[1]["output"]["stdout"]=="after-nonfatal" and not tests[1]["body_completed"]
        assert all(row["teardown_completed"] for row in tests)
        assert all(e["source"]["line"]>0 for events in grouped.values() for e in events)
        assert records[-1]["exit_code"]==1
        return tests,grouped,records[-1]
    snapshot=call(["--fixture-snapshot"],1)
    _,snapshot=snapshot.split("---JSON---\n",1)
    body,lines=snapshot.split("---JSONL---\n",1)
    report=json.loads(body)
    tests,events,summary=parse(lines)
    assert summary["elapsed_ns"]==report["elapsed_ns"]
    for index,(actual,test) in enumerate(zip(report["tests"],tests)):
        assert test["info"]==actual["info"] and test["elapsed_ns"]==actual["elapsed_ns"]
        assert test["output"]==actual["output"]
        for event,evidence in zip(actual["events"],events[index]):
            for key,value in event.items(): assert evidence[key]==value
    parse(call(["--format","jsonl"],1))
    print("actual JSONL record order/individual valid lines, common matcher owned values/results/source/fatality and captured output verified")

if __name__=="__main__":
    main()
