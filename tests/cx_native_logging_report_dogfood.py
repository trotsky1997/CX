"""Probe actual original logging-report project and JUnit renderer."""
import argparse
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-native-logging-report"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual native logging report",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    doc=json.loads(r.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(3,0,0)
    unit=doc["unitRunners"][name+"/unit"]
    cases={t["info"]["name"]:t for t in unit["report"]["tests"]}
    assert set(cases)=={"ring retention","structured selection","imported logging adapter"}
    for case in cases.values():
        assert case["status"]=="passed" and case["body_completed"] and case["teardown_completed"]
        assert case["events"] and all(e["passed"] and e["source"]["line"]>0 for e in case["events"])
    def output(case):
        return bytes(cases[case]["output"]["stdout_bytes"])
    assert output("ring retention")==b"retained=2 overwritten=1 match=0"
    assert output("structured selection")==b"recorded=4 match=3 limit0=0"
    head,nested=output("imported logging adapter").split(b"\n",1)
    assert head==b"delivered=6 match=2 categories=cx.test.run,cx.test.case,cx.test.assertion,cx.test.case,cx.test.case,cx.test.skip,"
    tree=ET.fromstring(nested)
    rows={c.attrib["name"]:c for c in tree.iter("testcase")}
    assert set(rows)=={"pass","fail","skip"}
    assert rows["fail"].find("failure") is not None and rows["skip"].find("skipped") is not None
    assert rows["pass"].find("failure") is None and rows["pass"].find("skipped") is None
    # Genuine public JUnit runner on the same produced executable, no alternative loader.
    exe=Path(unit["program"]).resolve(strict=True)
    assert exe.is_relative_to(a.workspace.resolve(strict=True))
    j=subprocess.run([str(exe),"--format","junit","--capture-output"],
        cwd=a.workspace,capture_output=True,text=True,timeout=30)
    print("actual standalone JUnit",j.returncode,j.stdout,j.stderr,flush=True)
    assert j.returncode==0
    outer={c.attrib["name"]:c for c in ET.fromstring(j.stdout).iter("testcase")}
    assert set(outer)==set(cases)
    assert all(c.find("failure") is None and c.find("skipped") is None for c in outer.values())
    assert outer["ring retention"].findtext("system-out")==output("ring retention").decode()
    assert outer["structured selection"].findtext("system-out")==output("structured selection").decode()
    print("actual logging field/cursor selection + imported logger adapter + standalone JUnit")
if __name__=="__main__":
    main()
