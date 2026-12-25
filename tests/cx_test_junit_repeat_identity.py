"""Instrument actual newly built local fixture runner and parse both JUnit formats."""
import argparse
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    def call(fmt):
        run=subprocess.run([program,"--repeat","2","--format",fmt,"--capture-output"],
                           capture_output=True,text=True,timeout=20)
        assert run.returncode==1,(fmt,run.stdout,run.stderr)
        print(fmt,"exit",run.returncode,run.stdout,sep="\n")
        return run.stdout
    report=json.loads(call("json"))
    assert (report["selected"],report["passed"],report["failed"],report["skipped"])==(2,2,1,1)
    rows={row["info"]["id"]+"#"+str(row["repetition"]):row for row in report["tests"]}
    assert len(rows)==4
    assert set(rows)=={"suite%2Fa/case%230#0","suite%2Fa/case%230#1",
                       "suite%2Fb/case%230#0","suite%2Fb/case%230#1"}
    for fmt in ("junit","junit-suites"):
        tree=ET.fromstring(call(fmt))
        assert (tree.get("tests"),tree.get("failures"),tree.get("skipped"))==("4","1","1")
        cases=tree.findall(".//testcase")
        assert len(cases)==4 and len({case.get("name") for case in cases})==4
        for case in cases:
            row=rows[case.get("name")]
            assert case.get("classname")==row["info"]["suite"]
            assert case.findtext("system-out","")==row["output"]["stdout"]
            assert case.findtext("system-err","")==row["output"]["stderr"]
            assert (case.find("failure") is not None)==(row["status"]=="failed")
            assert (case.find("skipped") is not None)==(row["status"]=="skipped")
            assert row["setup_completed"] and row["teardown_completed"]
            assert any(e["source"]["line"]>0 for e in row["events"])
    print("actual repeated JUnit XML identities unique, counts/status/source events/captured output match actual JSON")

if __name__=="__main__":
    main()
