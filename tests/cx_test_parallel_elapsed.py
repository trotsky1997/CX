"""Read actual parallel run emitted trace and same-result formatted durations."""
import argparse
from decimal import Decimal
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    run=subprocess.run([program,"--fixture-snapshot"],capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual parallel worker report snapshot: exit",run.returncode,run.stdout)
    trace,body=run.stdout.split("---JSON---\n",1)
    body,human=body.split("---HUMAN---\n",1)
    human,junit=human.split("---JUNIT---\n",1)
    junit,grouped=junit.split("---JUNIT-SUITES---\n",1)
    assert "workers-distinct=1 overlap=1 peak=2 active-after-join=0 constructed=3 destroyed=3 setups=3 teardowns=3" in trace
    body_ns=list(map(int,trace.split("body-ns=",1)[1].strip().split(",")))
    report=json.loads(body)
    assert (report["selected"],report["passed"],report["failed"],report["skipped"])==(3,1,1,1)
    assert [row["info"]["name"] for row in report["tests"]]==["a","b","c"]
    assert [row["status"] for row in report["tests"]]==["passed","failed","skipped"]
    assert f"run elapsed: {report['elapsed_ns']} ns\n" in human
    rows={row["info"]["name"]:row for row in report["tests"]}
    for index,(name,row) in enumerate(rows.items()):
        assert body_ns[index]<=row["elapsed_ns"]<=report["elapsed_ns"]
        assert f"{row['status']} parallel-elapsed.{name} [0] {row['elapsed_ns']} ns" in human
        assert row["setup_completed"] and row["teardown_completed"]
        assert any(event["source"]["line"]>0 for event in row["events"])
        assert "output" not in row
    for xml in (junit,grouped):
        tree=ET.fromstring(xml)
        assert Decimal(tree.get("time"))*10**9==report["elapsed_ns"]
        assert (tree.get("tests"),tree.get("failures"),tree.get("skipped"))==("3","1","1")
        for case in tree.findall(".//testcase"):
            assert Decimal(case.get("time"))*10**9==rows[case.get("name")]["elapsed_ns"]
    print("actual 2 overlapping workers joined; 3 stable mixed records; body intervals enclosed, same-result human/JSON/both JUnit exact")

if __name__=="__main__":
    main()
