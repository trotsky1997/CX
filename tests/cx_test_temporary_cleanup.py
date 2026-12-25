"""Check real fixture-owned filesystem entries after the actual runner exits."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="cx-actual-fixture-") as td:
        parent=Path(td)
        sentinel=parent/"sentinel.txt"; sentinel.write_text("keep caller-owned root file")
        run=subprocess.run([runner,"--cleanup-probe"],env={**os.environ,"CX_TEST_TEMP_PARENT":td},
                           capture_output=True,text=True,timeout=20)
        assert run.returncode==1,(run.stdout,run.stderr)
        print("actual filesystem child",run.returncode,run.stdout)
        report=json.loads(run.stdout)
        assert (report["selected"],report["passed"],report["failed"],report["skipped"])==(4,1,3,0)
        dirs=set()
        for r in report["tests"]:
            name=r["info"]["name"]
            records=dict(s.split("=",1) for s in r["output"]["stdout"].splitlines())
            directory=Path(records["directory"]); file=Path(records["file"])
            assert directory.parent==parent and file.parent==directory and directory not in dirs
            dirs.add(directory); assert not file.exists()
            events=r["events"]
            assert any(e["passed"] and e["expression"]=="CoreFS wrote fixture bytes" for e in events)
            teardown=[e for e in events if e["phase"]=="teardown"]
            assert any(e["passed"] and e["expression"]=="owned file bytes available at teardown" for e in teardown)
            if name=="cleanup-failure":
                failed=[e for e in teardown if not e["passed"]]
                assert len(failed)==1 and not failed[0]["fatal"] and "cx.fs.temporary.remove_failed" in failed[0]["message"]
                assert list(directory.iterdir())==[directory/"explicit-extra.txt"]
                assert (directory/"explicit-extra.txt").read_text()=="caller-owned extra"
                (directory/"explicit-extra.txt").unlink(); directory.rmdir()
            else:
                assert not directory.exists()
            if name=="setup-failure":
                assert not r["body_started"] and any(e["phase"]=="setup" and e["kind"]=="exception" for e in events)
            elif name=="teardown-failure":
                assert r["body_completed"] and any(e["kind"]=="exception" for e in teardown)
            elif name=="success":
                assert r["status"]=="passed" and r["teardown_completed"]
        assert len(dirs)==4 and list(parent.iterdir())==[sentinel]
        assert sentinel.read_text()=="keep caller-owned root file"
        print("actual unique per-invocation CoreFS dirs, file bytes, setup and teardown failures, cleanup failure with unowned entry, caller root retained")
if __name__=="__main__":
    main()
