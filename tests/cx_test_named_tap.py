"""Exercise actual named-case standalone TAP output and actual cancellation."""
import argparse
from pathlib import Path
import subprocess

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    runner=str(args.runner.resolve(strict=True))
    run=subprocess.run([runner,"--tag","named","--format","tap"],capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual standalone TAP",run.returncode,run.stdout)
    lines=run.stdout.splitlines()
    assert lines[:2]==["TAP version 13","1..3"]
    points=[l for l in lines if l.startswith(("ok ","not ok "))]
    assert len(points)==3 and points[1].startswith("ok 2 - Named.values/") and ":pass [0]" in points[1]
    assert points[0].startswith("not ok 1 - Named.values/") and ":fail [0]" in points[0]
    assert points[2].startswith("ok 3 - Named.values/") and ":skip [0] # SKIP " in points[2]
    assert points[2].endswith("skip-start-"+"b"*(1024-len("skip-start-"))+"...[truncated]")
    assert run.stdout.count('expression: "failure-')==8
    assert "omitted_events: 2" in run.stdout
    assert ('message: "start-'+"a"*(1024-len("start-"))+'...[truncated]"') in run.stdout
    assert "failure-8" not in run.stdout and "failure-9" not in run.stdout
    assert run.stdout.count('file: "named_fixture.cpp"')==9
    assert "line: 73" in run.stdout and "line: 91" in run.stdout
    assert lines.count("  ---")==3 and lines.count("  ...")==3
    stop=subprocess.run([runner,"--cancellation-probe"],capture_output=True,text=True,timeout=20)
    print("actual cancellation TAP",stop.returncode,stop.stdout)
    assert stop.returncode==2
    lines=stop.stdout.splitlines()
    assert lines[:2]==["TAP version 13","1..2"]
    points=[l for l in lines if l.startswith(("ok ","not ok "))]
    assert points[0].startswith("ok 1 - Cancellation.values/") and ":first [0]" in points[0]
    assert points[1]=="not ok 2 - run cancelled" and "later" not in stop.stdout and len(points)==2
    print("actual TAP plan, source and bounded diagnostic fields/events, skip directive, cancellation and child exits verified")
if __name__=="__main__":
    main()
