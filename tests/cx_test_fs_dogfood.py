"""Exercise original filesystem test member with real file roundtrip/error/cleanup traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-fs-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original FS project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(3,0,0)
    expected={
        "local_file_io":"cx-write:11;cx-read:native text;stdio:17:hello\nfilesystem\n;cleanup:0,0;",
        "path_errors":"missing:1;read-open:1;write-open:1;changed:0;cleanup:0;",
        "local_tree_copy_uses_typed_file_copy":"tree:1,1,1,9;data:copy data;missing:cx.fs.tree.source_status;native-error:1;cleanup:0;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(), (name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original two FS cases and tree compile regression: typed roundtrip, missing parent failure, owned cleanup")
if __name__=="__main__":
    main()
