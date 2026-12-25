"""Instrument actual report snapshots without comparing runs or establishing a baseline."""
import argparse
from decimal import Decimal
import json
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    run=subprocess.run([program,"--fixture-snapshot"],capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual same-run format snapshot: exit",run.returncode,run.stdout)
    _,body=run.stdout.split("---JSON---\n",1)
    body,human=body.split("---HUMAN---\n",1)
    human,junit=human.split("---JUNIT---\n",1)
    junit,grouped=junit.split("---JUNIT-SUITES---\n",1)
    report=json.loads(body)
    assert (report["passed"],report["failed"],report["skipped"])==(1,1,1)
    assert f"run elapsed: {report['elapsed_ns']} ns\n" in human
    assert human.count("run elapsed: ")==1
    assert human.endswith("1 passed, 1 failed, 1 skipped\n")
    rows={row["info"]["name"]:row for row in report["tests"]}
    for name,row in rows.items():
        assert f"{row['status']} elapsed.{name} [0] {row['elapsed_ns']} ns" in human
        assert row["setup_completed"] and row["teardown_completed"]
        assert any(event["source"]["line"]>0 for event in row["events"])
    for xml in (junit,grouped):
        tree=ET.fromstring(xml)
        assert Decimal(tree.get("time"))*10**9==report["elapsed_ns"]
        for case in tree.findall(".//testcase"):
            assert Decimal(case.get("time"))*10**9==rows[case.get("name")]["elapsed_ns"]
    direct=subprocess.run([program,"--format","human","--capture-output"],
                          capture_output=True,text=True,timeout=20)
    assert direct.returncode==1,(direct.stdout,direct.stderr)
    print("actual direct standalone human: exit",direct.returncode,direct.stdout)
    assert re.search(r"(?m)^run elapsed: [0-9]+ ns$",direct.stdout)
    assert direct.stdout.endswith("1 passed, 1 failed, 1 skipped\n")
    print("actual same-run human and XML nanoseconds exactly equal JSON; direct standalone field and exit preserved")

if __name__=="__main__":
    main()
