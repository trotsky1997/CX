"""Instrument actual test-to-log records and severity filtering."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    run=subprocess.run([str(args.runner.resolve(strict=True)),"--fixture-snapshot"],
                       capture_output=True,text=True,timeout=20)
    assert run.returncode==0,(run.stdout,run.stderr)
    print("actual native fixture exit",run.returncode,run.stdout)
    def records(text): return [json.loads(line) for line in text.splitlines() if line.strip()]
    def fields(record): return {f["name"]:f["value"] for f in record["fields"]}
    for label,exit_code,cancelled,total,error_count in [
        ("mixed",1,False,11,5),("cancelled",2,True,3,2),
        ("registration",2,False,2,2),("healthy",0,False,2,0)]:
        data=run.stdout.split(f"---{label}---\n---REPORT---\n",1)[1].split("---END---\n",1)[0]
        actual,logs=data.split("---LOG---\n",1)
        logs,errors=logs.split("---ERROR---\n",1)
        actual,logs,errors=map(records,(actual,logs,errors))
        assert len(logs)==total and len(errors)==error_count
        summary=next(item for item in actual if item["type"]=="run")
        assert logs[0]["category"]=="cx.test.run"
        assert logs[0]["level"]==("info" if exit_code==0 else "error")
        assert fields(logs[0])["exit_code"]==summary["exit_code"]==exit_code
        assert fields(logs[0])["cancelled"]==summary["cancelled"]==cancelled
        assert fields(logs[0])["elapsed_ns"]==summary["elapsed_ns"]
        assert fields(logs[0])["ok"]==summary["ok"]
        assert all(item["level"]=="error" for item in errors)
        if exit_code!=0: assert errors[0]["category"]=="cx.test.run"
        tests=[item for item in actual if item["type"]=="test"]
        cases=[item for item in logs if item["category"]=="cx.test.case"]
        assert len(cases)==len(tests)
        for case,test in zip(cases,tests):
            attrs=fields(case)
            assert (attrs["case_id"],attrs["repetition"],attrs["elapsed_ns"],attrs["outcome"])==(
                test["info"]["id"],test["repetition"],test["elapsed_ns"],test["status"])
            assert test["setup_completed"] and test["teardown_completed"]
        diagnostics=[item for item in logs if item["category"] in ("cx.test.assertion","cx.test.skip")]
        real_events=[item for item in actual if item["type"]=="event" and (item["kind"]!="assertion" or not item["passed"])]
        assert len(diagnostics)==len(real_events)
        for record,event in zip(diagnostics,real_events):
            source=event["source"]
            assert record["source"]["file"]==source["file"] and record["source"]["line"]==source["line"]>0
            test=tests[event["test_index"]]
            assert fields(record)["case_id"]==test["info"]["id"]
        if cancelled: assert any(item["category"]=="cx.test.run.error" for item in logs)
        if label=="registration": assert any(item["category"]=="cx.test.registration" for item in logs)
    print("actual typed logging summary/case/diagnostic events match JSONL run/ids/elapsed/source; cancelled + registration error threshold retained, healthy filtered")

if __name__=="__main__":
    main()
