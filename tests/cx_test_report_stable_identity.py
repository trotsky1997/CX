"""Instrument actual standalone runner identities and all ordinary report views."""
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
    def call(args,code):
        run=subprocess.run([program,*args],capture_output=True,text=True,timeout=20)
        assert run.returncode==code,(run.stdout,run.stderr)
        print("actual",args,"exit",code,run.stdout)
        return run.stdout
    text=call(["--fixture-snapshot"],1)
    _,text=text.split("---JSON---\n",1)
    text,human=text.split("---HUMAN---\n",1)
    human,junit=human.split("---JUNIT---\n",1)
    junit,grouped=junit.split("---JUNIT-SUITES---\n",1)
    report=json.loads(text)
    assert (report["passed"],report["failed"],report["skipped"])==(1,1,1)
    rows={row["info"]["id"]:row for row in report["tests"]}
    assert set(rows)=={"a/b.c","a.b/c","a/skip"}
    assert all(f'id="{identity}"' in human for identity in rows)
    bad=rows["a.b/c"]
    assert bad["output"]["stdout"]=="after-nonfatal" and not bad["body_completed"] and bad["teardown_completed"]
    events=bad["events"]
    assert len(events)==2 and not events[0]["fatal"] and events[1]["fatal"]
    assert all(not event["passed"] and event["source"]["line"]>0 for event in events)
    for xml in (junit,grouped):
        root=ET.fromstring(xml)
        cases={(c.get("classname"),c.get("name")):c for c in root.findall(".//testcase")}
        assert set(cases)=={("a","b.c"),("a.b","c"),("a","skip")}
        failed=cases[("a.b","c")]
        assert failed.findtext("system-out")=="after-nonfatal"
        details=failed.find("failure").text
        for event in events:
            for value in (event["expression"],event["message"],str(event["source"]["line"])):
                assert value in details and value in human
        assert "[nonfatal]" in details and "[fatal]" in details
        assert "[nonfatal]" in human and "[fatal]" in human
    listed=json.loads(call(["--list","--format","json"],0))
    assert set(listed["ids"])==set(rows)
    good=json.loads(call(["--id","a/b.c","--format","json"],0))
    assert good["passed"]==1 and good["tests"][0]["output"]["stdout"]=="pass-body"
    bad=json.loads(call(["--id","a.b/c","--format","json"],1))
    assert bad["failed"]==1 and bad["tests"][0]["output"]["stdout"]=="after-nonfatal"
    print("actual ambiguous display pair distinctly selectable by stable IDs; all formats retain real failure expressions/fatality/source and outcomes")

if __name__=="__main__":
    main()
