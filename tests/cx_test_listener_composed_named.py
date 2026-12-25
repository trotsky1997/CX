"""Instrument real serial callback order and composed resource lifetimes."""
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
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual composed named registry exit",run.returncode,run.stdout)
    trace,text=run.stdout.split("---LISTENER---\n",1)
    assert "resource-counts=16,16,0 failures=6" in trace
    notices,text=text.split("---JSON---\n",1)
    notices=[tuple(line.split("|",4)) for line in notices.splitlines()]
    report=json.loads(text)
    assert (report["selected"],report["repeat"],report["passed"],report["failed"],report["skipped"])==(4,2,2,4,2)
    expected=[]
    for row in report["tests"]:
        identity=row["info"]["id"]; rep=str(row["repetition"]); name=row["info"]["name"]
        expected.append(("start",identity,rep,"0",""))
        for event in row["events"]:
            if event["kind"]=="exception" or (event["kind"]=="assertion" and not event["passed"]):
                expected.append(("failure",identity,rep,str(event["source"]["line"]),event["message"] or event["expression"]))
        expected.append(("end",identity,rep,"0",row["status"]))
        output=row["output"]["stdout"]
        prefix="construct:A;setup:A;construct:B;setup:B;"
        suffix="tear:B;tear:A;destroy:B;destroy:A;"
        assert output.startswith(prefix) and output.endswith(suffix) and "construct:C" not in output
        if name=="partial":
            assert output==prefix+suffix and not row["body_started"]
            assert row["events"][0]["phase"]=="setup"
        else:
            value=next(v for k,v in [("pass input",11),("fail input",22),("skip input",33)] if name.endswith(k))
            assert output==prefix+f"body:{value};"+suffix
            if value==22: assert len(row["events"])==2
    assert notices==expected
    print("actual serial listener start/failure/end per invocation ordered exactly, composed resources reverse teardown/destruction, named values and partial setup verified")

if __name__=="__main__":
    main()
