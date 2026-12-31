#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One selected Native Strict probe of the actual cxabi source action."""
import argparse,json,os,re,subprocess,time,tomllib
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--plan-observation",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    source=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True)
    sdk=driver.parent.parent
    relative="src/runtime/cxabi.cpp";src=source/relative
    manifest_path=source/"packages/cxabi/cx.toml"
    manifest=tomllib.loads(manifest_path.read_text())
    assert manifest["package"]["name"]=="cxabi" and manifest["native"]["sources"]==[relative]
    assert manifest["package"]["cpp"]==29 and manifest["safety"]["mode"]=="strict"
    observation=json.loads(a.plan_observation.read_text());inventory=observation["sourceInventory"]
    assert inventory["complete"] and inventory["kind"]=="canonical-cx-package-plan"
    assert observation["sourceRoot"]==str(source)
    actions=[row for row in inventory["actions"] if row["id"]=="tu/cxabi/"+relative]
    assert len(actions)==1 and actions[0]["target"]=="cxabi" and actions[0]["source"]==str(src)
    raw_plan=a.plan_observation.resolve().parent/"cx-plan.stdout"
    plan=json.loads(raw_plan.read_text())
    assert plan["target"]=="linux-x64" and plan["profile"]=="dev"
    config=plan["packages"]["cxabi"]["config"]
    assert config["cpp"]==manifest["package"]["cpp"] and relative in config["native"]["sources"]
    assert config["native"]["common"]==manifest["native"]["common"]
    assert "dev" not in config["native"] and "linux-x64" not in config["native"].get("target",{})
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    obj=out/"cxabi.o";diag=out/"cxabi.diagnostic.json";safety=out/"cxabi.safety.jsonl";typed=out/"cxabi.typed.json"
    common=manifest["native"].get("common",{})
    argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
          f"-std=c++{manifest['package']['cpp']}","--strict","-nostdinc","-nostdinc++",
          f"--sysroot={sdk/'sysroot'}","-O0","-fdiagnostics-color=never","-ffreestanding",
          "--sdk-component=freestanding-runtime"]
    for item in common.get("includes",[]): argv+=["-I",source/item]
    for item in common.get("system-includes",[]): argv+=["-isystem",source/item]
    argv+=common.get("flags",[])
    for item in common.get("defines",[]): argv+=["-D",item]
    argv += [f"--diagnostic-facts={diag}",f"--safety-report={safety}",f"--typed-facts={typed}","-c",src,"-o",obj]
    t=time.monotonic_ns();trace=out/"cxabi.trace"
    proc=subprocess.run([a.strace,"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],
        cwd=source,env={**os.environ,"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,text=True,timeout=120)
    elapsed=time.monotonic_ns()-t
    (out/"cxabi.stdout").write_text(proc.stdout);(out/"cxabi.stderr").write_text(proc.stderr)
    raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
    detail={"schema":"cx-native-required-tu-frontier/1","scope":"original-cxabi-single-action-only","action":actions[0],
      "manifest":str(manifest_path),"canonicalPlan":str(raw_plan),"manifestCommon":common,"planProfile":plan["profile"],"planObservation":str(a.plan_observation.resolve()),"requires":manifest.get("requires",{}),
      "argv":list(map(str,argv)),"exitCode":proc.returncode,"elapsedNs":elapsed,"executed":executed,
      "objectExists":obj.exists(),"nativeCompileRequests":1,"nativeCompiles":int(diag.is_file() or safety.is_file() or obj.exists()),"nativeLinks":0,"targetInvoked":False,"fullProductAccepted":False}
    if diag.is_file():detail["diagnostics"]=json.loads(diag.read_text())
    if safety.is_file():detail["safetySummary"]=json.loads(safety.read_text().splitlines()[-1])
    (out/"observation.json").write_text(json.dumps(detail,indent=2))
    assert executed==[str(driver)] and "execveat(" not in raw and "connect(" not in raw
    if proc.returncode!=0:
        assert proc.returncode in (1,2) and not obj.exists() and not typed.exists(),detail
        if diag.is_file():assert detail["diagnostics"]["accepted"] is False
        else:assert proc.returncode==2 and proc.stderr.strip(),detail
        if safety.is_file(): assert detail["safetySummary"]["accepted"] is False
    else:
        assert obj.is_file() and obj.read_bytes().startswith(bytes([127])+b"ELF")
        assert typed.is_file() and json.loads(typed.read_text())["accepted"]
        assert safety.is_file() and detail["safetySummary"]["accepted"]
    print(json.dumps(detail))
if __name__=="__main__":main()
