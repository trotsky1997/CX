"""Run actual optional module package and verify emitted fixture phases and cleanup."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    name="cx-native-test-fs-module-test"
    result=subprocess.run([str(args.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
        cwd=args.workspace,capture_output=True,text=True,timeout=780)
    print("actual imported fixture module",result.returncode,result.stdout,result.stderr,flush=True)
    assert result.returncode==0
    doc=json.loads(result.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(1,0,0)
    outer=doc["unitRunners"][name+"/unit"]["report"]["tests"][0]
    assert outer["status"]=="passed" and outer["body_completed"] and outer["teardown_completed"]
    assert outer["events"] and all(e["passed"] and e["source"]["line"]>0 for e in outer["events"])
    raw=bytes(outer["output"]["stdout_bytes"])
    records=raw.split(b"\n",3)
    assert len(records)==4
    observed={}
    for line in records[:3]:
        mode,phases,dir_name,file_name=line.decode().split("|")
        directory,file=Path(dir_name),Path(file_name)
        assert file.parent==directory and not directory.exists() and not file.exists()
        assert not directory.parent.exists()
        observed[mode]=(phases,directory)
    assert {k:v[0] for k,v in observed.items()}=={"success":"SBT","setup-failure":"ST","teardown-failure":"SBT"}
    assert len({v[1] for v in observed.values()})==3
    nested=json.loads(records[3])
    cases={t["info"]["name"]:t for t in nested["tests"]}
    assert len(cases)==3
    assert {k:v["status"] for k,v in cases.items()}=={"success":"passed","setup-failure":"failed","teardown-failure":"failed"}
    assert all(t["teardown_completed"] for key,t in cases.items() if key!="teardown-failure")
    assert not cases["setup-failure"]["body_completed"] and cases["teardown-failure"]["body_completed"]
    for mode,case in cases.items():
        events=case["events"]
        assertions=[e for e in events if e["kind"]=="assertion"]
        exceptions=[e for e in events if e["kind"]=="exception"]
        assert len(assertions)==(2 if mode=="setup-failure" else 3)
        assert all(e["passed"] and e["source"]["line"]>0 for e in assertions)
        assert [e["message"] for e in exceptions]==([] if mode=="success" else [
            "uncaught exception: fixture "+mode.replace("-"," ")])
        assert all(not e["passed"] and e["source"]["line"]==0 for e in exceptions)
    print("actual distinct owned temporary fixtures: SBT/ST/SBT, owned files and parents gone")
if __name__=="__main__":
    main()
