"""Verify genuine local typed workflow and imported module with CX native runner."""
import argparse
import json
import re
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    a=p.parse_args()
    name="cx-model-capnp-workflow-tests"
    r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=a.workspace,capture_output=True,text=True,timeout=780)
    print("actual local Capnp test workflow",r.returncode,r.stdout,r.stderr,flush=True)
    assert r.returncode==0
    doc=json.loads(r.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(2,0,0)
    cases={t["info"]["name"]:t for t in doc["unitRunners"][name+"/unit"]["report"]["tests"]}
    assert set(cases)=={"descriptor_wire_typed_fanout","rpc_module_local_echo"}
    for t in cases.values():
        assert t["status"]=="passed" and t["body_completed"] and t["teardown_completed"]
        assert t["events"] and all(e["passed"] and e["source"]["line"]>0 for e in t["events"])
    raw=bytes(cases["descriptor_wire_typed_fanout"]["output"]["stdout_bytes"]).decode()
    assert "PASS actual Schema/wire/typed client/bridge/fanout lifecycle" in raw
    m=re.search(r"dynamic_wire_bytes=(\d+) patched_wire_bytes=(\d+)",raw)
    assert m and int(m[1])>0 and int(m[2])>0
    assert "dispatched=7 fanout_callbacks=4 fanout_children=2 rollback_children=1 explicit_cancel=1 fulfilled_raii=1 pending_raii=1 final_count=11 final_child=7 pending=0" in raw
    assert bytes(cases["rpc_module_local_echo"]["output"]["stdout_bytes"])==b"module_wire_bytes=1 value=42 pending=0 pipeline=0"
    print("actual local descriptor→typed fanout, rollback/cancellation/RAII; imported module echo42")
if __name__=="__main__":
    main()
