"""Exercise original GPUI scene model unit and independently check observed layout/command state."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-gpui-scene-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual original GPUI scene project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(9,0,0)
    expected={
        "commands_and_clips":"10,20,100,80;12,24,30,40;",
        "capacity_and_recovery":"before-clear:1,0;cleared:0,1;commands:1;",
        "owned_image_rejects_missing_resources":"commands:0;store:0;lease:1;",
        "vertical_layout_geometry":"10,20,100,15;45,45,30,35;",
        "shrink_respects_minimum":"0,0,30,20;30,0,20,20;",
        "empty_layout":"empty:0;collapsed:0,0,0,0;",
        "vertical_element_composition":"children:2;text:Heading,Content;3,6,80,12;3,22,80,24;",
        "custom_paint_failure":"commands:1;",
        "shared_sort_model_and_action":"action:gpui.table.sort;keys:2;order:3,2,1;invalid-preserved:1;"
    }
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert expected.keys()==rows.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert bytes(r["output"]["stdout_bytes"])==trace.encode(),(name,r["output"])
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original eight GPUI scene cases plus shared sort regression: clip/command ownership, capacity, min/max geometry and composition")
if __name__=="__main__":
    main()
