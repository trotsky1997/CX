"""Exercise original in-memory application frame/request tests and ordinary lifecycle traces."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-ipc-frame-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=420)
    print("actual original IPC frame project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(8,0,0)
    expected={
        "wire_layout_and_round_trip":"encoded:27;decoded:3;id-preserved:1;bytes:1;",
        "fragmented_and_coalesced_stream":"frames:2;payloads:3,2;pending:0;",
        "truncated_stream_and_reset":"recovered:1;recovered:1;recovered:1;recovered:1;",
        "malformed_headers_are_sticky":"",
        "bounded_payload_and_frame_count":"",
        "completion_and_ownership":"completed:0,1;taken:1;remaining:0,0;",
        "cancellation_and_close":"cancel-id:1;next-id-distinct:1;closed:1;pending-retained:0,0;",
        "limits_and_invalid_replies":"taken:1;new-admission:1;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(),(name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original eight IPC frame/request cases: local roundtrip, stream framing, ownership, cancellation and admission")
if __name__=="__main__":
    main()
