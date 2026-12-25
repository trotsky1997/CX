"""Exercise original CXC child toolchain test using a caller-supplied real SDK wrapper."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import re

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-cxc-toolchain-tests"
    env=dict(os.environ,CX_CXC_TEST_EXECUTABLE=str(args.cxc.resolve(strict=True)))
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,env=env,capture_output=True,text=True,timeout=420)
    print("actual original CXC toolchain project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(2,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)=={"version","compile_owned_source"}
    for name,r in rows.items():
        assert r["status"]=="passed" and r["setup_completed"] and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        trace=bytes(r["output"]["stdout_bytes"]).decode()
        pattern=r"version-exit:0;cancelled:0;output-bytes:([1-9][0-9]*);" if name=="version" else r"compile-exit:0;cancelled:0;object-bytes:([1-9][0-9]*);"
        assert re.fullmatch(pattern,trace), (name,trace)
    print("actual original CXC native child --version and compile-only object: successful status, nonzero output and owned cleanup")
if __name__=="__main__":
    main()
