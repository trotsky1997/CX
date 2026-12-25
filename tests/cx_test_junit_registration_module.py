"""Actual JUnit registration coordinates via public test runner."""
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
    name="cx-native-test-junit-registration-test"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual junit-registration module",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    d=json.loads(r.stdout)
    assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
    row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
    assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
    physical=bytes(row["output"]["stdout_bytes"]).decode()
    assert physical.startswith("JUNIT-BEGIN\n")
    legacy,rest=physical.removeprefix("JUNIT-BEGIN\n").split("GROUP-BEGIN\n",1)
    grouped,encoded=rest.split("JSON-BEGIN\n",1)
    original=json.loads(encoded)
    issues=original["registration_issues"]
    assert original["exit_code"]==2 and original["tests"]==[] and len(issues)==4
    seen={}
    expected=[]
    for issue in issues:
        id=issue["info"]["id"]
        seen[id]=seen.get(id,0)+1
        expected.append(id+"#registration"+str(seen[id]))
    assert len(set(expected))==4
    for xml,kind,klass in ((legacy,"error","cx-test.registration"),(grouped,"failure","cx::test")):
        tree=ET.fromstring(xml)
        assert tree.get("tests")=="4" and tree.get("skipped")=="0"
        assert tree.get("errors")==("4" if kind=="error" else "0")
        assert tree.get("failures")==("0" if kind=="error" else "4")
        cases=tree.findall(".//testcase")
        assert [x.get("name") for x in cases]==expected
        for case,issue in zip(cases,issues):
            assert case.get("classname")==klass
            source=issue["info"]["source"]
            assert case.get("file")==source["file"] and case.get("line")==str(source["line"])
            node=case.find(kind)
            assert node is not None and node.get("message")==issue["message"]
            assert "id: "+issue["info"]["id"] in node.text
            loc=lambda x: f'{x["file"]}:{x["line"]}:{x["column"]}'
            assert "source: "+loc(source) in node.text
            prev=issue["previous_source"]
            if prev["line"]: assert "previous source: "+loc(prev) in node.text
            else:
                assert "previous source:" not in node.text
                assert "x"*1023+"...[truncated]" in node.text and "é" not in node.text
        assert '&amp;' in xml and '&quot;' in xml
    print("actual both XML registration views: four unique synthetic cases, true current and duplicate original coordinates, caller-owned source escaped and bounded")
if __name__=="__main__":
    main()
