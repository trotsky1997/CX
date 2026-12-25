"""Observe actual legacy protocol and separate native runner output."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    def run(argv,expected):
        child=subprocess.run([runner,*argv],capture_output=True,text=True,timeout=20)
        print("actual child",argv,child.returncode,child.stdout,child.stderr)
        assert child.returncode==expected
        return child
    good=run(["sample",'{"value":42,"want":42}',"legacy_answer"],0)
    assert good.stdout=='CX_RESULT {"actual":42}\n' and good.stderr=="callback executed\n"
    mismatch=run(["sample",'{"value":7,"want":42}',"legacy_answer"],1)
    assert mismatch.stdout=='CX_RESULT {"actual":7}\n' and mismatch.stderr.count("callback executed")==1
    assert "expected 42, got 7" in mismatch.stderr
    wrong=run(["sample",'{"value":42,"want":42}',"wrong"],2)
    assert not wrong.stdout and "callback executed" not in wrong.stderr
    invalid=run(["sample","{","legacy_answer"],1)
    assert not invalid.stdout and "callback executed" not in invalid.stderr
    native=run(["--tag","compat","--format","json"],1)
    assert not native.stdout.startswith("CX_RESULT ") and not native.stderr
    doc=json.loads(native.stdout)
    assert (doc["selected"],doc["passed"],doc["failed"])==(2,1,1)
    rows={r["info"]["name"]:r for r in doc["tests"]}
    legacy=rows["legacy-in-native"]
    assert legacy["output"]["stdout"]=='CX_RESULT {"actual":42}\n'
    assert len(legacy["events"])==2 and all(e["passed"] for e in legacy["events"])
    failure,=rows["native-failure"]["events"]
    assert not failure["passed"] and failure["source"]["line"]==42 and failure["source"]["column"]==3
    assert failure["message"]=="native assertion remains independent"
    print("actual legacy protocol pass/mismatch/entry/parse and independent native JSON Context framing verified")
if __name__=="__main__":
    main()
