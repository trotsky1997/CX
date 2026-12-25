"""Instrument actual bounded capture and default JSON runner, parsing real XML."""
import argparse
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    parser.add_argument("--default-json",type=Path)
    args=parser.parse_args()
    program=str(args.runner.resolve(strict=True))
    run=subprocess.run([program,"--fixture-snapshot"],capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual bounded snapshot: exit",run.returncode,run.stdout)
    trace,body=run.stdout.split("---JSON---\n",1)
    body,human=body.split("---HUMAN---\n",1)
    human,junit=human.split("---JUNIT---\n",1)
    junit,grouped=junit.split("---JUNIT-SUITES---\n",1)
    assert "caller-streams-restored=1 independent-prefix-limits=5/5" in trace
    report=json.loads(body)
    assert (report["failed"],report["skipped"])==(1,1)
    rows={row["info"]["name"]:row for row in report["tests"]}
    bad=rows["a-fail"]["output"]
    good=rows["b-skip"]["output"]
    assert bad["stdout_bytes"]==[65,0,255,66,67] and bad["stderr_bytes"]==list(b"errlo")
    assert bad["stdout"]=="A\x00\ufffdBC" and bad["stderr"]=="errlo"
    assert bad["stdout_truncated"] and bad["stderr_truncated"]
    assert good["stdout_bytes"]==list(b"okay") and good["stderr_bytes"]==list(b"123")
    assert not good["stdout_truncated"] and not good["stderr_truncated"]
    assert human.count("[truncated]")==2 and "stderr: \"errlo\" [truncated]" in human
    for xml in (junit,grouped):
        tree=ET.fromstring(xml)
        cases={case.get("name"):case for case in tree.findall(".//testcase")}
        assert set(cases)==set(rows)
        assert cases["a-fail"].findtext("system-out")=="A\ufffd\ufffdBC\n[truncated]"
        assert cases["a-fail"].findtext("system-err")=="errlo\n[truncated]"
        assert cases["b-skip"].findtext("system-out")=="okay"
        assert cases["b-skip"].findtext("system-err")=="123"
        for name,case in cases.items():
            row=rows[name]
            assert row["setup_completed"] and row["teardown_completed"]
            assert any(e["source"]["line"]>0 for e in row["events"])
    default=subprocess.run([program,"--id","capture/default-bound","--format","json"],
        capture_output=True,text=True,timeout=20)
    assert default.returncode==0 and not default.stderr,(default.returncode,default.stderr)
    if args.default_json: args.default_json.write_text(default.stdout)
    report=json.loads(default.stdout)
    assert report["passed"]==1
    output=report["tests"][0]["output"]
    assert len(output["stdout_bytes"])==65536 and output["stdout_bytes"]==[120]*65536
    assert output["stdout_truncated"] and not output["stderr_truncated"]
    assert output["stderr_bytes"]==[76,69]
    print("actual default JSON child exit0: stdout retained=65536/65537, truncation=true, stderr/clog bytes=[76,69], no capture flag")
    print("actual same-result raw byte arrays, human markers, both XML legal projections/markers, lifecycle verified")

if __name__=="__main__":
    main()
