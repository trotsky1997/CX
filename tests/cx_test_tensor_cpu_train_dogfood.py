"""Exercise selected original CPU Tensor workspace members only on supported native runtime."""
import argparse
import json
import math
from pathlib import Path
import re
import subprocess

def run_member(cx,workspace,member,expected_names):
    cmd=[str(cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=workspace,capture_output=True,text=True,timeout=1000)
    print("actual original tensor project",member,run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(len(expected_names),0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)==set(expected_names)
    cap={}
    for name,r in rows.items():
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        cap[name]=bytes(r["output"]["stdout_bytes"]).decode()
    return cap

def cpu(cx,workspace):
    batch="".join(f"{(x+1)*(y+1)*(i*2+j+1)};" for x in range(2) for y in range(3) for i in range(2) for j in range(2))
    expected={
        "allocation_and_copy":"zero:0;copy:7;original:-4;",
        "strided_view_and_owner_move":"before:6;borrowed:19;packed:6;contiguous:0,1;",
        "broadcast_add_and_scale":"22;44;66;28;50;72;",
        "matrix_multiplication":"22;28;49;64;",
        "batched_matmul_broadcast":batch,
        "incompatible_shapes_and_bounds":"shape:1,1;bounds:1;",
        "unary_and_ieee_division":"0;0;3;ieee:1,1,1;"
    }
    cap=run_member(cx,workspace,"cx-native-tensor-cpu-tests",expected)
    assert cap==expected
    print("actual CPU original seven cases: allocation, views, broadcast, matmul and IEEE outputs")

def train(cx,workspace):
    cap=run_member(cx,workspace,"cx-native-tensor-train-tests",
                   ("loss_optimizer_checkpoint_flow","rejects_bad_loss_and_preserves_optimizer_state"))
    m=re.fullmatch(r"loss:([^;]+);update:([^,]+),([^;]+);step:1;checkpoint-step:1;moments:([^,]+),([^,]+),([^,]+),([^;]+);groups:1,1,1,1;image-bytes:([1-9][0-9]*);",cap["loss_optimizer_checkpoint_flow"])
    assert m,cap
    values=[float(m.group(i)) for i in range(1,8)]
    expected=[math.log1p(math.exp(-2)),0.9,-0.9,0.5,-0.25,0.25,0.0625]
    assert all(math.isclose(a,b,abs_tol=1e-6) for a,b in zip(values,expected)),values
    assert cap["rejects_bad_loss_and_preserves_optimizer_state"]=="invalid-loss:1;bad-step:1;retained-step:0;good-step:1;"
    print("actual training original two cases: loss, AdamW update, restored moments/maps, failed-step retention")

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    p.add_argument("--member",choices=("cpu","train"),required=True)
    args=p.parse_args()
    (cpu if args.member=="cpu" else train)(args.cx,args.workspace)

if __name__=="__main__":
    main()
