#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser();p.add_argument("--cx",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--core-cxc",type=Path,required=True);p.add_argument("--modular-cxc",type=Path,required=True)
    p.add_argument("--previous-native-cxc",type=Path);p.add_argument("--strace",default="strace");a=p.parse_args()
    cx=a.cx.resolve(strict=True);core=a.core_cxc.resolve(strict=True);modular=a.modular_cxc.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s27-sdk-",dir=a.work) as td:
        base=Path(td);logs=base/"logs";logs.mkdir();observations=[]
        def call(root,driver,*args,status=0):
            trace=logs/str(len(observations));before=time.monotonic_ns()
            r=subprocess.run([a.strace,"-f","-e","trace=execve,openat,newfstatat,statx","-s","8192","-o",str(trace),str(cx),*args,"--json"],
                cwd=root,env={**os.environ,"NO_COLOR":"1","CX_CXC":str(driver)},capture_output=True,text=True,timeout=120)
            allrows=trace.read_text().splitlines()
            rows=[l for l in allrows if "execve(" in l and re.search(r"= 0$",l)]
            sdk_material=[l for l in allrows if any(x in l for x in ("cx.sdk.bmi","cx.sdk.obj")) and "execve(" not in l]
            assert r.returncode==status,(args,r.returncode,r.stdout,r.stderr)
            report=json.loads(r.stdout);observations.append({"args":args,"driver":str(driver),"exitCode":r.returncode,
                "elapsedNs":time.monotonic_ns()-before,"exec":rows,"moduleMaterialAccess":sdk_material})
            return report,rows,sdk_material
        def inspect(driver,*components,status=0):
            flags=[]
            for component in components:flags+=["--component",component]
            return call(base,driver,"toolchain","show","--target","linux-x64",*flags,status=status)
        # Modular metadata is not a claim that unselected optional
        # material was opened. Core default reads exactly core closure.
        shown,rows,material=inspect(modular)
        assert (shown["manifest"], shown["parser"]) == ("TOML 1.0", "CX native TOML")
        sdk=shown["nativeSdk"];assert sdk["profile"]=="native-modular" and sdk["installedComponents"]==["core","modules"]
        assert sdk["selectedComponents"]==["core"] and "modules" not in sdk["components"] and not material
        assert sdk["assemblyScope"]=="native-sdk-components-v1"
        assert sdk["work"]["moduleBmiBytes"]==sdk["work"]["moduleObjectBytes"]==sdk["work"]["moduleRecords"]==0
        assert len(rows)==3 and sum('"sdk", "inspect"' in l for l in rows)==1,rows
        selected,rows,material=inspect(modular,"core","modules")
        picked=selected["nativeSdk"];component=picked["components"]["modules"]
        assert picked["selectedComponents"]==["core","modules"] and picked["capabilities"]["sdkAssemblyScope"]=="native-sdk-components-v1"
        assert component["module"]=="cx.sdk" and component["cxxEdition"]==23
        assert component["bmiBytes"]==Path(component["bmi"]).stat().st_size and component["objectBytes"]==Path(component["obj"]).stat().st_size
        assert {r["symbol"] for r in component["exportRecords"]}=={"cx_sdk_min","cx_sdk_max"}
        assert picked["work"]["moduleRecords"]==2 and picked["work"]["moduleBmiBytes"]==component["bmiBytes"]
        assert any("cx.sdk.bmi" in l and "openat(" in l for l in material) and any("cx.sdk.obj" in l and "openat(" in l for l in material),material
        assert len(rows)==3 and sum('"sdk", "inspect"' in l and '"--component", "modules"' in l for l in rows)==1
        minimal,rows,material=inspect(core,"core")
        assert minimal["nativeSdk"]["profile"]=="native-minimal" and minimal["nativeSdk"]["installedComponents"]==["core"] and not material
        missing,rows,material=inspect(core,"modules",status=1)
        assert missing["error"]["code"]=="sdk" and not any('"-c"' in l for l in rows)
        duplicate,rows,_=inspect(modular,"core","core",status=1)
        assert duplicate["error"]["code"]=="sdk" and len(rows)==1
        unsupported,rows,_=call(base,modular,"toolchain","show","--target","linux-arm64",status=1)
        assert unsupported["error"]["code"]=="compiler" and len(rows)==1
        if a.previous_native_cxc:
            old,rows,_=inspect(a.previous_native_cxc.resolve(),status=1)
            assert "native-sdk-components-v1" in old["error"]["message"] and not any('"sdk", "inspect"' in l for l in rows)
        ordinary=base/"core-app";ordinary.mkdir()
        (ordinary/"cx.toml").write_text('[package]\nname="basic"\nversion="1.0.0"\ncpp=26\n[toolchain]\ncompiler="cxc"\n[native]\nkind="app"\nmodules=false\nsources=["main.cpp"]\n')
        (ordinary/"main.cpp").write_text('#include <cstdint>\nint main(){std::int32_t x=42;return x;}\n')
        run,rows,material=call(ordinary,modular,"run","--offline",status=42)
        assert run["compiler"]["nativeSdk"]["selectedComponents"]==["core"] and not material
        assert sum('"-c"' in l and '"--strict"' in l for l in rows)==1 and sum("--linker=cxclinker" in l for l in rows)==1
        moduleapp=base/"module-app";moduleapp.mkdir()
        (moduleapp/"cx.toml").write_text('[package]\nname="app"\nversion="1.0.0"\ncpp=23\n[toolchain]\ncompiler="cxc"\n[native]\nkind="app"\nmodules=true\nsdk-component="modules"\nsources=["main.cpp"]\n')
        (moduleapp/"main.cpp").write_text('import cx.sdk;\nint main(){return cx_sdk_min(40,20)+cx_sdk_max(20,22);}\n')
        strict,rows,_=call(moduleapp,modular,"run","--offline",status=1)
        assert strict["error"]["code"]=="module" and len(rows)==1
        modrun,rows,material=call(moduleapp,modular,"run","--offline","--mode","ordinary-module",status=42)
        assert modrun["nativeSdkModule"]==component and modrun["moduleImportMode"]=="ordinary-native"
        assert modrun["nativeModuleImport"]["modulesLoaded"]==1 and modrun["nativeModuleImport"]["importedCalls"]==2
        assert modrun["nativeModuleImport"]["safety"]=="ordinary-native" and modrun["exitCode"]==42
        assert len(modrun["units"])==1 and modrun["units"][0]["dependencyFacts"]["scope"]=="native-tu-dependencies-v1"
        compile=[l for l in rows if '"-c"' in l];link=[l for l in rows if "--linker=cxclinker" in l]
        assert len(compile)==len(link)==1 and "--module-import=cx.sdk="+component["bmi"] in compile[0] and '"--strict"' not in compile[0]
        assert component["obj"] in link[0] and not any("--module-provider" in l for l in rows)
        missing,rows,_=call(moduleapp,core,"run","--offline","--mode","ordinary-module",status=1)
        assert missing["error"]["code"]=="sdk" and not any('"-c"' in l or "--linker=cxclinker" in l or f'execve("{modrun["executable"]}"' in l for l in rows)
        print(json.dumps({"coreOnModular":sdk,"selected":picked,"minimal":minimal["nativeSdk"],"moduleRun":modrun,
                         "coreRun":run,"observations":observations}))
if __name__=="__main__":main()
