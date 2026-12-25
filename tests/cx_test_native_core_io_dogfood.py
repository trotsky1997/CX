"""Exercise the original Core IO package and verify actual partial I/O recovery evidence."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-core-io-tests","--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=220)
    print("actual original Core IO project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(6,0,0)
    expected={
        "span_reader_and_writer_partial_and_error":"read:0,2,3,0;write:0,2,2,0;sink:abcd;error:cx.io.no_space;",
        "owned_line_stream_partial_reads_crlf_and_independent_ownership":"1:0:1:alpha;2:7:1:beta;3:12:0:gamma;detached:alpha;raw:a\r,b;",
        "owned_line_stream_incomplete_line_and_budget_error":"drop:1;first:one;budget:3,2,4;",
        "owned_line_stream_validation_cancellation_and_reader_error":"cancel:6,2;reader:3,2;sticky:1;",
        "transfer_session_eof_limit_exact_and_no_space":"eof:15,15;repeat:15,15;limit:7,7;exact:7,7;short:15,15,0;no-space:8,6,2;pending:67;",
        "transfer_session_partial_io_fault_recovery_and_validation":"write-stop:6,3,3;pending:345;read-stop:9,9,0;finished:16,16;payload:0123456789ABCDEF;"}
    rows={r["info"]["name"]:r for r in doc["unitRunners"]["cx-native-core-io-tests/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        # CRLF and arbitrary payload bytes are compared through raw capture.
        assert bytes(r["output"]["stdout_bytes"])==trace.encode()
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original six Core IO rows: partial progress, owned CRLF lines, budget/cancel, pending retention and recovered exact bytes")
if __name__=="__main__":
    main()
