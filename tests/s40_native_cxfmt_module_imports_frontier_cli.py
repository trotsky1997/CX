#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One ordinary Native compile-only probe of an original required CX formatter TU."""
import argparse,json,os,re,shutil,subprocess,time,tomllib
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--plan-observation",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    p.add_argument("--unit",choices=("module-imports","cpp-layout"),default="module-imports")
    a=p.parse_args()
    source=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True)
    sdk=driver.parent.parent
    package="cx"
    stem={"module-imports":"cxfmt_module_imports","cpp-layout":"cxfmt_cpp"}[a.unit]
    relative="src/"+stem+".cpp"
    src=source/relative;manifest_path=source/"packages"/package/"cx.toml"
    assert src.is_file()
    manifest=tomllib.loads(manifest_path.read_text())
    assert manifest["package"]["name"]==package and manifest["package"]["cpp"]==29
    assert manifest["native"]["sources"].count(relative)==1
    observation=json.loads(a.plan_observation.read_text());inventory=observation["sourceInventory"]
    assert inventory["complete"] and inventory["kind"]=="canonical-cx-package-plan"
    assert observation["sourceRoot"]==str(source)
    assert len(inventory["actions"])==938
    actions=[row for row in inventory["actions"] if row["id"]=="tu/"+package+"/"+relative]
    assert len(actions)==1 and actions[0]["target"]==package and actions[0]["source"]==str(src) and actions[0]["present"]
    raw_plan=a.plan_observation.resolve().parent/"cx-plan.stdout"
    plan=json.loads(raw_plan.read_text())
    assert plan["target"]=="linux-x64" and plan["profile"]=="dev"
    prior=plan["packages"][package]["config"]
    assert prior["cpp"]==29 and relative in prior["native"]["sources"]
    common=manifest["native"]["common"];original_common=prior["native"]["common"]
    # The earlier completed owned-vendor include migration is the only
    # allowed root-role difference; no ambient include directories.
    assert common["includes"]==original_common["includes"]+original_common["systemIncludes"]
    assert common["defines"]==original_common["defines"] and common["flags"]==original_common["flags"]
    assert "system-includes" not in common
    assert manifest["native"]["target"]["linux-x64"]==prior["native"]["target"]["linux-x64"]=={"link":["-lcrypto"]}
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    obj=out/(stem+".o");diag=out/"unit.diagnostic.json"
    typed=out/"unit.typed.json";dep=out/"unit.dependencies.json";trace=out/"unit.trace"
    argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
          "-std=c++29","-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}",
          "-O0","-fdiagnostics-color=never","-ffreestanding","--sdk-component=freestanding-runtime"]
    for item in common["includes"]:argv+=["-I",source/item]
    argv+=common["flags"]
    for item in common["defines"]:argv+=["-D",item]
    argv += [f"--diagnostic-facts={diag}",f"--typed-facts={typed}",f"--dependency-facts={dep}","-c",src,"-o",obj]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    t=time.monotonic_ns()
    proc=subprocess.run([str(tracer),"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],
        cwd=source,env=env,capture_output=True,timeout=120)
    elapsed=time.monotonic_ns()-t
    (out/"unit.stdout").write_bytes(proc.stdout);(out/"unit.stderr").write_bytes(proc.stderr)
    raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
    detail={"schema":"cx-native-required-tu-frontier/1","scope":{"module-imports":"original-cxfmt-module-imports-ordinary-single-action-only","cpp-layout":"original-cxfmt-cpp-layout-ordinary-single-action-only"}[a.unit],
        "action":actions[0],"sourceBytes":src.stat().st_size,"manifest":str(manifest_path),"canonicalPlan":str(raw_plan),
        "manifestCommon":common,"originalPlanCommon":original_common,"planProfile":plan["profile"],
        "planObservation":str(a.plan_observation.resolve()),"requires":manifest.get("requires",{}),
        "argv":list(map(str,argv)),"exitCode":proc.returncode,"elapsedNs":elapsed,"executed":executed,
        "objectExists":obj.exists(),"nativeCompileRequests":1,"nativeCompiles":int(diag.is_file() or obj.exists()),
        "nativeLinks":0,"targetInvoked":False,"strict":False,"fullProductAccepted":False}
    if diag.is_file():detail["diagnostics"]=json.loads(diag.read_text())
    if typed.is_file():detail["typedAccepted"]=json.loads(typed.read_text()).get("accepted")
    if dep.is_file():detail["dependencyAccepted"]=json.loads(dep.read_text()).get("accepted")
    def save():(out/"observation.json").write_text(json.dumps(detail,indent=2)+"\n")
    save()
    assert executed==[str(driver)] and "execveat(" not in raw and "connect(" not in raw
    if proc.returncode!=0:
        assert proc.returncode in (1,2) and not obj.exists(),detail
        if diag.is_file():assert detail["diagnostics"]["accepted"] is False
        else:assert proc.returncode==2 and proc.stderr.strip(),detail
        assert detail.get("typedAccepted") is not True and detail.get("dependencyAccepted") is not True
    else:
        assert obj.is_file() and obj.read_bytes().startswith(bytes([127])+b"ELF")
        d=json.loads(dep.read_text());t=json.loads(typed.read_text())
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert t["accepted"] and t["safety"]=="ordinary-native"
        inputs={Path(x["path"]).resolve() for x in d["inputs"]}
        # Check exact real source and local dependency chain, not an isolated
        # substitute. Standard wrappers come from the actual selected SDK.
        own={src.resolve(),(source/"src/cxfmt_internal.hpp").resolve(),(source/"src/cxfmt.hpp").resolve()}
        if a.unit=="module-imports":own.add((source/"src/cxfmt_module_imports.hpp").resolve())
        assert own<=inputs
        detail.update(objectBytes=obj.stat().st_size,dependencyInputs=len(d["inputs"]),typedSafety=t["safety"])
        save()
        if a.unit=="cpp-layout":
            # A read-only physical inventory after acceptance; not another compiler action.
            physical=subprocess.run(["readelf","-W","-s","-r",str(obj)],capture_output=True,timeout=30)
            (out/"unit.readelf").write_bytes(physical.stdout);(out/"unit.readelf.stderr").write_bytes(physical.stderr)
            assert physical.returncode==0
            imports=[line.split()[-1] for line in physical.stdout.decode().splitlines() if len(line.split())>=8 and line.split()[6]=="UND"]
            detail["physicalImports"]=sorted(set(imports));save()
    print(json.dumps(detail))
if __name__=="__main__":main()
