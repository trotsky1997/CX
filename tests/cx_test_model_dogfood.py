"""Exercise original native model fixture and independently check typed field/errors."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-model-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual original Model project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(4,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)=={"decode_fields","encode_fields","invalid_fields","owns_decoded_strings"}
    cap={}
    for name,r in rows.items():
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        cap[name]=bytes(r["output"]["stdout_bytes"]).decode()
    assert cap["decode_fields"]==cap["owns_decoded_strings"]=="name:Ada;city:Singapore;"
    assert json.loads(cap["encode_fields"])=={"name":"Ada","city":"Singapore"}
    errors=json.loads(cap["invalid_fields"])
    assert errors["format"]=="cx.model.errors/1" and errors["truncated"] is False
    assert len(errors["errors"])==2
    assert {(e["type"],tuple(e["loc"])) for e in errors["errors"]}=={("string_type",("name",)),("string_type",("city",))}
    print("actual original four Model cases: typed field validation, owned values, exact serialization and per-field issues")
if __name__=="__main__":
    main()
