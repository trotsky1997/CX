"""Instrument actual local fixture: registration source in JUnit vs JSON events."""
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
        run=subprocess.run([program,"--format",fmt,"--capture-output"],
            capture_output=True,text=True,timeout=20)
        assert run.returncode==1,(fmt,run.stdout,run.stderr)
        print(fmt,"exit",run.returncode,run.stdout,sep="\n")
        return run.stdout
    report=json.loads(call("json"))
    assert report["failed"]==2
    rows={row["info"]["name"]:row for row in report["tests"]}
    known=rows["known-registration"]["info"]["source"]
    unknown=rows["unknown-registration"]["info"]["source"]
    assert known["file"].endswith("cx_test_junit_source_file.cpp") and known["line"]>0
    assert unknown is None or not unknown["file"]
    for fmt in ("junit","junit-suites"):
        tree=ET.fromstring(call(fmt))
        cases={c.get("name"):c for c in tree.findall(".//testcase")}
        assert set(cases)==set(rows)
        assert cases["known-registration"].get("file")==known["file"]
        assert cases["unknown-registration"].get("file") is None
        assert (tree.get("tests"),tree.get("failures"))==("2","2")
        for name,case in cases.items():
            row=rows[name]
            assert row["setup_completed"] and row["teardown_completed"]
            event=next(e for e in row["events"] if not e["passed"])
            assert event["source"]["line"]>0
            assert event["source"]["file"].endswith("cx_test_junit_source_file.cpp")
            assert str(event["source"]["line"]) in case.find("failure").text
            assert case.findtext("system-out")==row["output"]["stdout"]
    print("actual known registration file matches JSON, unknown file omitted; both failures preserve real event source and output")

if __name__=="__main__":
    main()
