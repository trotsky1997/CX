#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""New selected Native formatter source wave; earlier objects are never inputs."""
import argparse,json,os,re,shutil,subprocess,time,tomllib
from pathlib import Path
ROLES = {'src/cxfmt_toml.cpp': (11574, 'cp146-cxfmt-current-core-four-owners/toml-layout/observation.json'), 'src/cxfmt.cpp': (15174, 'cp146-cxfmt-current-core-four-owners/fmt-core/observation.json'), 'src/cxfmt_json_layout.cpp': (9730, 'cp145-cxfmt-current-selected-layout-trio/json-layout/observation.json'), 'src/cxfmt_cpp_contract_layout.cpp': (11780, 'cp145-cxfmt-current-selected-layout-trio/cpp-contract-layout/observation.json'), 'src/cxfmt_initializer_layout.cpp': (8727, 'cp145-cxfmt-current-selected-layout-trio/initializer-layout/observation.json'), 'src/cxfmt_capnp.cpp': (8808, 'cp152-cxfmt-next-counted-move-current/capnp-layout/observation.json'), 'src/cxfmt_cpp29_requires_groups.cpp': (8824, 'cp153-cxfmt-markdown-utility-requires-membership-current/cpp29-requires-layout/observation.json'), 'src/cxfmt_markdown.cpp': (5136, 'cp154-cxfmt-markdown-borrow-comparison-current/markdown-layout/observation.json'), 'src/cxfmt_module_imports.cpp': (7765, 'cp155-cxfmt-current-five-direct-owners/current-module-imports/observation.json'), 'src/cxfmt_includes.cpp': (5059, 'cp155-cxfmt-current-five-direct-owners/current-include-sort/observation.json'), 'src/cxfmt_preprocessor_layout.cpp': (6416, 'cp155-cxfmt-current-five-direct-owners/current-preprocessor-layout/observation.json'), 'src/cxfmt_cpp.cpp': (20946, 'cp155-cxfmt-current-five-direct-owners/current-cpp-layout/observation.json'), 'src/cxfmt_cpp2.cpp': (15775, 'cp155-cxfmt-current-five-direct-owners/current-cpp2-layout/observation.json'), 'src/cxfmt_lexer.cpp': (12114, 'cp156-cxfmt-current-four-transitive-owners/current-lexer/observation.json'), 'src/cxfmt_cpp2_contract_layout.cpp': (6216, 'cp156-cxfmt-current-four-transitive-owners/current-cpp2-contracts/observation.json'), 'src/cxfmt_cpp2_import_layout.cpp': (8155, 'cp156-cxfmt-current-four-transitive-owners/current-cpp2-imports/observation.json'), 'src/cxfmt_cpp2_parameter_modes.cpp': (7142, 'cp156-cxfmt-current-four-transitive-owners/current-cpp2-params/observation.json')}

def save(p,x):p.write_text(json.dumps(x,indent=2)+"\n")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--sdk-discovery",type=Path,required=True)
    p.add_argument("--historical-work",type=Path,required=True)
    p.add_argument("--plan-observation",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--phase",choices=("toml","remaining"),required=True)
    p.add_argument("--accepted-toml",type=Path)
    a=p.parse_args()
    root=Path(__file__).resolve().parents[1]
    driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent;sysroot=sdk/"sysroot"
    discovery=a.sdk_discovery.resolve(strict=True);m=json.loads(discovery.read_text())
    assert m["schema"]=="cxc.native-sdk-discovery.v1" and m["accepted"]
    assert m["backend"]=="native" and m["frontend"]=="CXCfronted" and m["target"]=="linux-x64"
    assert m["profile"]=="native-freestanding-runtime" and m["driver"]==str(driver)
    assert m["root"]==str(sdk) and m["sysroot"]==str(sysroot)
    plan=json.loads(a.plan_observation.read_text());inv=plan["sourceInventory"]
    assert inv["complete"] and inv["kind"]=="canonical-cx-package-plan" and plan["sourceRoot"]==str(root)
    assert len(inv["actions"])==938
    cfg=tomllib.loads((root/"packages/cx/cx.toml").read_text())
    assert cfg["package"]["name"]=="cx" and cfg["package"]["cpp"]==29
    common=cfg["native"]["common"]
    actual={}
    for rel,(extent,prior) in ROLES.items():
        src=root/rel;assert src.stat().st_size==extent
        h=Path(a.historical_work/prior).resolve(strict=True);row=json.loads(h.read_text())
        assert row["schema"]=="cx-native-required-tu-frontier/1" and row["sourceBytes"]==extent
        assert row["action"]["source"]==str(src) and row["action"]["id"]=="tu/cx/"+rel
        assert row["manifestCommon"]==common and cfg["native"]["sources"].count(rel)==1
        assert row["argv"][0]!=str(driver) and f"--sysroot={sysroot}" not in row["argv"]
        match=[x for x in inv["actions"] if x["id"]==row["action"]["id"]]
        assert len(match)==1 and match[0]==row["action"]
        assert row["exitCode"]==(1 if rel=="src/cxfmt_toml.cpp" else 0)
        actual[rel]=(h,row)
    first="src/cxfmt_toml.cpp";retained={}
    if a.phase=="toml":
        assert a.accepted_toml is None;roles=[first]
    else:
        assert a.accepted_toml
        r=a.accepted_toml.resolve(strict=True);o=json.loads(r.read_text())
        assert o["scope"]=="coherent-new-selected-cxfmt-original-ordinary-single-action-only"
        assert o["action"]["source"]==str(root/first) and o["exitCode"]==0
        assert o["typedAccepted"] and o["dependencyAccepted"] and o["typedSafety"]=="ordinary-native"
        assert o["argv"][0]==str(driver) and f"--sysroot={sysroot}" in o["argv"]
        assert o["sdkDiscovery"]==str(discovery)
        assert Path(o["argv"][-1]).resolve(strict=True).stat().st_size==o["objectBytes"]
        retained[first]=str(r);roles=[x for x in ROLES if x!=first]
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    summary={"schema":"cx.native.formatter-coherent-source-wave.v1","compiler":str(driver),
        "sysroot":str(sysroot),"sdkDiscovery":str(discovery),"phase":a.phase,
        "retainedSameSelected":retained,"planned":roles,"actions":{},"nativeLinks":0,
        "targetInvoked":False,"strict":False,"fullProductAccepted":False}
    save(out/"group-observations.json",summary)
    tracer=Path(shutil.which("strace")).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for k in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH",
              "CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(k,None)
    for rel in roles:
        h,old=actual[rel];src=root/rel;unit=out/src.stem;unit.mkdir()
        obj=unit/(src.stem+".o");diag=unit/"unit.diagnostic.json";typed=unit/"unit.typed.json"
        dep=unit/"unit.dependencies.json";trace=unit/"unit.trace"
        argv=list(old["argv"]);argv[0]=str(driver)
        old_sysroot=[i for i,x in enumerate(argv) if x.startswith("--sysroot=")]
        assert len(old_sysroot)==1;argv[old_sysroot[0]]=f"--sysroot={sysroot}"
        for role,dest in (("--diagnostic-facts=",diag),("--typed-facts=",typed),("--dependency-facts=",dep)):
            ix=[i for i,x in enumerate(argv) if x.startswith(role)]
            assert len(ix)==1;argv[ix[0]]=role+str(dest)
        assert argv[-4:-1]==["-c",str(src),"-o"];argv[-1]=str(obj)
        t=time.monotonic_ns()
        q=subprocess.run([str(tracer),"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*argv],
            cwd=root,env=env,capture_output=True,timeout=120)
        elapsed=time.monotonic_ns()-t
        (unit/"unit.stdout").write_bytes(q.stdout);(unit/"unit.stderr").write_bytes(q.stderr)
        executed=re.findall(r'execve\("([^"]+)"',trace.read_text())
        row={"schema":"cx-native-required-tu-frontier/1","scope":"coherent-new-selected-cxfmt-original-ordinary-single-action-only",
             "action":old["action"],"sourceBytes":src.stat().st_size,"historicalArgvObservation":str(h),
             "sdkDiscovery":str(discovery),"argv":argv,"exitCode":q.returncode,"elapsedNs":elapsed,"executed":executed,
             "nativeCompileRequests":1,"nativeCompiles":int(diag.is_file() or obj.exists()),"nativeLinks":0,
             "targetInvoked":False,"strict":False,"fullProductAccepted":False,"objectExists":obj.exists()}
        save(unit/"observation.json",row)
        summary["actions"][rel]=str(unit/"observation.json");save(out/"group-observations.json",summary)
        assert executed==[str(driver)] and row["nativeCompiles"]==1
        d=json.loads(diag.read_text());assert d["complete"];row["diagnostics"]=d
        if q.returncode:
            assert not obj.exists() and not d["accepted"] and d["diagnosticCount"]>0
            save(unit/"observation.json",row)
            print(rel,"actual refusal",q.returncode,elapsed,flush=True)
            # Stop on genuine first semantic frontier; preserve all earlier accepts.
            return
        assert obj.is_file() and d["accepted"] and obj.read_bytes()[:4]==bytes([127])+b"ELF"
        df=json.loads(dep.read_text());tf=json.loads(typed.read_text())
        assert df["accepted"] and df["complete"] and df["objectBytes"]==obj.stat().st_size
        assert tf["accepted"] and tf["safety"]=="ordinary-native"
        files={Path(x["path"]).resolve() for x in df["inputs"]}
        assert src in files and all(x.is_relative_to(root) or x.is_relative_to(sysroot) for x in files)
        row.update(typedAccepted=True,dependencyAccepted=True,objectBytes=obj.stat().st_size,
                   dependencyInputs=len(df["inputs"]),typedSafety=tf["safety"])
        save(unit/"observation.json",row)
        elf=subprocess.run(["readelf","-W","-s","-r",str(obj)],capture_output=True,timeout=30)
        (unit/"unit.readelf").write_bytes(elf.stdout);(unit/"unit.readelf.stderr").write_bytes(elf.stderr)
        assert elf.returncode==0
        syms=[line.split() for line in elf.stdout.decode().splitlines()]
        imports=sorted({x[-1] for x in syms if len(x)>=8 and x[6]=="UND"})
        row["physicalImports"]=imports;row["physicalProjectImports"]=[x for x in imports if x.startswith("_ZN2cx3fmt")]
        row["physicalGlobalProjectDefinitions"]=[x for x in syms if len(x)>=8 and x[3:5]==["FUNC","GLOBAL"] and x[6]!="UND" and x[-1].startswith("_ZN2cx3fmt")]
        save(unit/"observation.json",row)
        assert row["physicalGlobalProjectDefinitions"],rel
        print(rel,"accepted",row["objectBytes"],elapsed,flush=True)
    summary["completePhase"]=True;save(out/"group-observations.json",summary)
if __name__=="__main__":main()
