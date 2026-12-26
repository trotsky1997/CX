#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One selected Native Strict probe of the actual cxrt source action."""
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
    relative="src/runtime/cxrt.cpp";src=source/relative
    manifest_path=source/"packages/cxrt/cx.toml"
    manifest=tomllib.loads(manifest_path.read_text())
    assert manifest["package"]["name"]=="cxrt" and manifest["native"]["sources"]==[relative]
    assert manifest["package"]["cpp"]==29 and manifest["safety"]["mode"]=="strict"
    observation=json.loads(a.plan_observation.read_text());inventory=observation["sourceInventory"]
    assert inventory["complete"] and inventory["kind"]=="canonical-cx-package-plan"
    assert observation["sourceRoot"]==str(source)
    actions=[row for row in inventory["actions"] if row["id"]=="tu/cxrt/"+relative]
    assert len(actions)==1 and actions[0]["target"]=="cxrt" and actions[0]["source"]==str(src)
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    obj=out/"cxrt.o";diag=out/"cxrt.diagnostic.json";safety=out/"cxrt.safety.jsonl";typed=out/"cxrt.typed.json"
    common=manifest["native"].get("common",{})
    argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
          f"-std=c++{manifest['package']['cpp']}","--strict","-nostdinc","-nostdinc++",
          f"--sysroot={sdk/'sysroot'}","-O0","-fdiagnostics-color=never","-ffreestanding",
          "--sdk-component=freestanding-runtime"]
    for item in common.get("includes",[]): argv+=["-I",source/item]
    for item in common.get("defines",[]): argv+=["-D",item]
    argv += [f"--diagnostic-facts={diag}",f"--safety-report={safety}",f"--typed-facts={typed}","-c",src,"-o",obj]
    t=time.monotonic_ns();trace=out/"cxrt.trace"
    proc=subprocess.run([a.strace,"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],
        cwd=source,env={**os.environ,"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,text=True,timeout=120)
    elapsed=time.monotonic_ns()-t
    (out/"cxrt.stdout").write_text(proc.stdout);(out/"cxrt.stderr").write_text(proc.stderr)
    raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
    detail={"schema":"cx-native-required-tu-frontier/1","scope":"original-cxrt-single-action-only","action":actions[0],
      "manifest":str(manifest_path),"planObservation":str(a.plan_observation.resolve()),"requires":manifest.get("requires",{}),
      "argv":list(map(str,argv)),"exitCode":proc.returncode,"elapsedNs":elapsed,"executed":executed,
      "objectExists":obj.exists(),"nativeCompiles":1,"nativeLinks":0,"targetInvoked":False,"fullProductAccepted":False}
    if diag.is_file():detail["diagnostics"]=json.loads(diag.read_text())
    if safety.is_file():detail["safetySummary"]=json.loads(safety.read_text().splitlines()[-1])
    (out/"observation.json").write_text(json.dumps(detail,indent=2))
    assert executed==[str(driver)] and "execveat(" not in raw and "connect(" not in raw
    if proc.returncode!=0:
        assert proc.returncode==1 and not obj.exists() and not typed.exists(),detail
        assert diag.is_file() and detail["diagnostics"]["accepted"] is False
        if safety.is_file(): assert detail["safetySummary"]["accepted"] is False
    else:
        assert obj.is_file() and obj.read_bytes().startswith(bytes([127])+b"ELF")
        assert typed.is_file() and json.loads(typed.read_text())["accepted"]
        assert safety.is_file() and detail["safetySummary"]["accepted"]
    print(json.dumps(detail))
if __name__=="__main__":main()
