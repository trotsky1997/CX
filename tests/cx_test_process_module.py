"""Build and execute a module-importing consumer of the real cx-test-process workspace package."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-test-process-module-test","--json","-j1"]
    for extra,expected in [([],0),(["--filter","mismatch"],1)]:
        run=subprocess.run([*cmd,*extra],cwd=args.workspace,capture_output=True,text=True,timeout=240)
        print("actual module package consumer",extra,run.returncode,run.stdout,run.stderr,flush=True)
        assert run.returncode==expected,(run.stdout,run.stderr)
        doc=json.loads(run.stdout)
        unit=doc["unitRunners"]["cx-native-test-process-module-test/unit"]
        row,=unit["report"]["tests"]
        assert row["output"]["stdout"]=="child-exit:7;stdout-bytes:12;stderr-bytes:12;"
        assert row["teardown_completed"]
        if expected==0:
            assert row["status"]=="passed" and all(e["passed"] for e in row["events"])
        else:
            fail,=[e for e in row["events"] if not e["passed"]]
            assert fail["expression"]=="process stdout matches" and fail["source"]["line"]==42
            assert fail["message"]=="stdout differs from expected bytes"
    print("actual module-import workspace package and transitive CoreApp child assertions succeeded")
if __name__=="__main__":
    main()
