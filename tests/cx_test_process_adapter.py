"""Inspect actual self-owned child process CoreApp data and assertion outcomes."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--runner",type=Path,required=True)
    args=p.parse_args()
    runner=str(args.runner.resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="cx-process-probe-") as td:
        root=Path(td); fixture=root/"fixture.txt"; fixture.write_text("owned fixture")
        child=subprocess.run([runner,"--process-probe",td],capture_output=True,text=True,timeout=20)
        print("actual process instrument child",child.returncode,child.stdout)
        assert child.returncode==1,(child.stdout,child.stderr)
        doc=json.loads(child.stdout)
        assert (doc["selected"],doc["passed"],doc["failed"])==(4,1,3)
        rows={r["info"]["name"]:r for r in doc["tests"]}
        for r in rows.values():
            assert r["teardown_completed"] and all(e["source"]["line"]==76 and e["source"]["column"]==4 for e in r["events"])
        exact=rows["cwd"]
        assert exact["status"]=="passed" and all(e["passed"] for e in exact["events"])
        assert exact["output"]["stdout"]=="cancelled=0;exited=1;code=7;out-truncated=0;err-truncated=0;out:"+",".join(str(b) for b in b"owned fixture")+",;err:"+",".join(str(b) for b in b"cwd-ok")+",;"
        trunc=rows["truncated"]
        assert trunc["output"]["stdout"]=="cancelled=0;exited=1;code=7;out-truncated=1;err-truncated=1;out:111,0,;err:101,;"
        assert [e["message"] for e in trunc["events"] if not e["passed"]]==["stdout was truncated","stderr was truncated"]
        for name in ("deadline","stop"):
            row=rows[name]
            trace=row["output"]["stdout"]
            assert trace.startswith("cancelled=1;exited=0;") and trace.endswith(";out:114,101,97,100,121,;err:;")
            event,=row["events"]; assert not event["passed"] and event["expression"]=="process completed without cancellation"
            assert event["message"]=="process was cancelled or its deadline expired"
        assert list(root.iterdir())==[fixture] and fixture.read_text()=="owned fixture"
        print("actual child cwd, independent bounded stdout/stderr NUL bytes, deadline and post-start stop, Context and caller fixture verified")
if __name__=="__main__":
    main()
