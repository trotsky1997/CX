"""Run original Core numeric native project and compare actual checked results."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p","cx-native-core-numeric-tests","--json","-j1"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=220)
    print("actual original Core numeric project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(4,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"]["cx-native-core-numeric-tests/unit"]["report"]["tests"]}
    expected={
        "checked_integer_arithmetic":"42,-5,-42,-7,-1,48;",
        "checked_arithmetic_reports_failures":"try_add:cx.core.overflow;try_sub:cx.core.overflow;try_mul:cx.core.overflow;try_div:cx.core.division_by_zero;try_div:cx.core.overflow;try_shl:cx.core.invalid_shift;",
        "bounded_construction_and_explicit_policies":"original:8;preserved:8;upper:10;lower:0;report:cx.core.out_of_range;division:cx.core.division_by_zero;",
        "dynamic_index_and_slice_preserve_range_errors":"found:30;tail:30,40;empty:0;errors:try_at:cx.core.out_of_range;try_at:cx.core.out_of_range;slice:cx.core.out_of_range;slice:cx.core.out_of_range;try_at:cx.core.out_of_range;"}
    assert rows.keys()==expected.keys()
    for name,trace in expected.items():
        r=rows[name]
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["output"]["stdout"]==trace
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
    print("actual original numeric 4 rows: checked values/error codes/operation IDs, bounded policies and dynamic range results")
if __name__=="__main__":
    main()
