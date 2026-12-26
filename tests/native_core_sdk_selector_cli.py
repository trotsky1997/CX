#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected Core header/module consumption through canonical CX."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time
from s01_native_first_dogfood_cli import exec_receipts,absolute,flag_path,safety_report

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--headers-cxc",type=Path,required=True)
    p.add_argument("--module-cxc",type=Path,required=True)
    p.add_argument("--old-cxc",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True);p.add_argument("--receipts",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    p.add_argument("--strict-only",action="store_true",help="repeat only affected Strict consumer evidence after verifier tightening")
    a=p.parse_args();cx=a.cx.resolve(strict=True)
    headers=a.headers_cxc.resolve(strict=True);module=a.module_cxc.resolve(strict=True);old=a.old_cxc.resolve(strict=True)
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve();observations=[]
    with tempfile.TemporaryDirectory(prefix="s34-cx-core-selected-",dir=a.work) as td:
        root=Path(td).resolve()
        def invoke(label,driver,cwd,args,status):
            trace=receipts/(label+".trace");before=time.monotonic_ns()
            run=subprocess.run([a.strace,"-f","-s","32768","-e","trace=execve,openat,newfstatat,statx,connect",
                    "-o",str(trace),str(cx),*args,"--json"],cwd=cwd,
                    env={**os.environ,"CX_CXC":str(driver),"NO_COLOR":"1","LC_ALL":"C"},
                    capture_output=True,text=True,timeout=180)
            (receipts/(label+".stdout")).write_text(run.stdout);(receipts/(label+".stderr")).write_text(run.stderr)
            raw=trace.read_text()
            assert run.returncode==status if status is not None else run.returncode!=0,(label,run.returncode,run.stdout,run.stderr)
            rows=exec_receipts(raw);assert rows
            compiles=[];links=[];queries=[];executed=[]
            for row in rows:
                exe=absolute(row["exe"],cwd);argv=row["argv"]
                if exe==cx:continue
                if exe==driver:
                    if "-c" in argv:
                        assert "--backend=native" in argv and "--compile-device=cpu" in argv
                        compiles.append(row)
                    elif "--linker=cxclinker" in argv:
                        assert "--backend=native" in argv
                        links.append(row)
                    else:
                        assert "--version" in argv or "sdk" in argv,row
                        queries.append(row)
                else:
                    assert exe.is_relative_to(cwd),row
                    executed.append(exe)
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                           for line in raw.splitlines()),raw
            observations.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-before,
              "cxExecutions":sum(absolute(row["exe"],cwd)==cx for row in rows),
              "queries":len(queries),"compileActions":len(compiles),"linkActions":len(links),"targetRuns":len(executed)})
            return run,raw,queries,compiles,links,executed
        def no_payload(raw,driver,header=True,mod=True):
            base=driver.parent.parent/"sysroot/usr/lib/cxc"
            banned=[]
            if header:banned.append(str(base/"core-headers"))
            if mod:banned.extend(str(base/"modules"/("cx.core."+ext)) for ext in ("bmi","obj"))
            accesses=[line for line in raw.splitlines() if "execve(" not in line and any(x in line for x in banned)]
            assert not accesses,accesses
        def show(label,driver,component=None,status=0):
            args=["toolchain","show"]
            if component:args.extend(("--component",component))
            run,raw,q,c,l,t=invoke(label,driver,root,args,status)
            assert not c and not l and not t
            if status is None:return None,raw
            assert sum("sdk" in x["argv"] and "inspect" in x["argv"] for x in q)==1
            data=json.loads(run.stdout);sdk=data["nativeSdk"]
            assert sdk["capabilities"]["corePackagingScope"]=="native-core-package-v1"
            return sdk,raw
        def app(name,source,component=None,modules=False):
            cwd=root/name;cwd.mkdir()
            descriptor=f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=23\n[native]\nkind="app"\noutput="{name}"\nmodules={str(modules).lower()}\nsources=["main.cpp"]\n'
            if component:descriptor+=f'sdk-component="{component}"\n'
            (cwd/"cx.toml").write_text(descriptor)
            (cwd/"main.cpp").write_text(source)
            return cwd
        def strict_cases():
            strict_source='#include <cx/core/strict.hpp>\nint main(){cx::ScalarMatrixStorage cells={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};cells[0]=42;return cells[0];}\n'
            strict=app("core-strict-app",strict_source,"core-headers")
            run,raw,q,c,l,t=invoke("strict-core-header",headers,strict,["run","--offline"],42)
            assert len(c)==len(l)==len(t)==1 and "--strict" in c[0]["argv"] and "--sdk-component=core-headers" in c[0]["argv"]
            strict_report=json.loads(run.stdout);strict_report=strict_report.get("data",strict_report)
            assert strict_report["compiler"]["nativeSdk"]["selectedComponents"]==["core","core-headers"]
            assert strict_report["exitCode"]==42 and strict_report["build"]["compiled"]==1 and strict_report["build"]["cached"]==0
            [link_detail]=strict_report["build"]["linkDetails"].values()
            proof=link_detail["nativeLink"]["proof"]
            assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
            assert proof["executableBytes"]==t[0].stat().st_size and proof["objects"]==2 and link_detail["inputs"]==1
            obj=flag_path(c[0]["argv"],"-o",strict)
            [sidecar]=list((strict/".cx/native").glob("*/obj/*.o.native-safety.jsonl"))
            assert sidecar==Path(str(obj)+".native-safety.jsonl") and str(sidecar) in raw
            policy,summary,findings=safety_report(sidecar)
            assert policy["mode"]==1 and policy["frontend"]=="CXCfronted" and policy["coreArrayScope"]=="native-core-fixed-array-v1"
            assert not findings and summary["accepted"] and summary["unsafe"]==summary["errors"]==0
            assert summary["arrayPhysicalRegions"]==16 and summary["objectBytes"]==obj.stat().st_size
            assert summary["arrayBoundsChecks"]==summary["arrayReadChecks"]+summary["arrayWriteChecks"]==2
            safe={"policy":policy,"summary":summary,"diagnostics":findings}
            (receipts/"strict-core-header.safety.jsonl").write_bytes(sidecar.read_bytes())
            no_payload(raw,headers,header=False)
            unselected=app("unselected-core",strict_source)
            run,raw,q,c,l,t=invoke("unselected-header-refused",module,unselected,["run","--offline"],None)
            assert len(c)==1 and not l and not t and "--sdk-component=core-headers" not in c[0]["argv"]
            no_payload(raw,module)
            return strict_report,safe
        if a.strict_only:
            strict_report,safe=strict_cases()
            print(json.dumps({"strictHeader":strict_report,"strictSafety":safe,"observations":observations}))
            return
        default,raw=show("default-on-module",module)
        assert default["installedComponents"]==["core","core-headers","core-module"] and default["selectedComponents"]==["core"]
        assert "core-headers" not in default["components"] and "core-module" not in default["components"]
        assert all(default["work"][k]==0 for k in ("coreHeaderFiles","coreHeaderBytes","coreModuleBmiBytes","coreModuleObjectBytes","coreModuleRecords"))
        no_payload(raw,module)
        selected_headers,raw=show("headers-on-module",module,"core-headers")
        assert selected_headers["selectedComponents"]==["core","core-headers"]
        h=selected_headers["components"]["core-headers"]
        expected=module.parent.parent/"sysroot/usr/lib/cxc/core-headers/include"
        assert h["path"]==str(expected) and h["headerFiles"]==25 and h["headerExtentBytes"]>0
        assert selected_headers["work"]["coreHeaderFiles"]==25 and selected_headers["work"]["coreHeaderBytes"]==0
        assert "core-module" not in selected_headers["components"]
        no_payload(raw,module,header=False)
        selected_module,_=show("module-selected",module,"core-module")
        assert selected_module["selectedComponents"]==["core","core-headers","core-module"]
        m=selected_module["components"]["core-module"]
        assert m["module"]=="cx.core" and m["exportedFunctions"]==2 and m["cxxEdition"]==23
        assert {x["name"] for x in m["exportRecords"]}=={"cx_core_byte_in_range","cx_core_capacity_in_range"}
        show("missing-module",headers,"core-module",None)
        show("previous-sdk",old,"core-headers",None)
        run,raw,q,c,l,t=invoke("conflicting-components",module,root,
                ["toolchain","show","--component","modules","--component","core-headers"],None)
        assert not c and not l and not t
        invalid=app("invalid-core-component","int main(){return 42;}\n","core-unknown")
        run,raw,q,c,l,t=invoke("unknown-manifest-component",module,invalid,["run","--offline"],None)
        assert not c and not l and not t
        assert "sdk-component" in run.stdout+run.stderr
        full=app("core-header-app",'#include <cx/core.hpp>\nint main(){cx::ByteBuffer b;unsigned int value=0u;if(!b.try_append(42u)||!b.try_read(0,value))return 1;return static_cast<int>(value);}\n',"core-headers")
        run,raw,q,c,l,t=invoke("ordinary-core-header",headers,full,["run","--mode","ordinary-native","--offline"],42)
        assert len(c)==len(l)==len(t)==1
        assert "--sdk-component=core-headers" in c[0]["argv"] and "--strict" not in c[0]["argv"]
        ordinary=json.loads(run.stdout);ordinary=ordinary.get("data",ordinary)
        assert ordinary["compiler"]["nativeSdk"]["selectedComponents"]==["core","core-headers"]
        assert ordinary["nativePackageMode"]=="ordinary-native" and ordinary["exitCode"]==42
        [unit]=ordinary["units"]
        dep=unit["dependencyFacts"]
        installed_include=headers.parent.parent/"sysroot/usr/lib/cxc/core-headers/include"
        assert str(installed_include/"cx/core.hpp") in {x["path"] for x in dep["inputs"]}
        assert str(installed_include/"cx/core/byte_buffer.hpp") in {x["path"] for x in dep["inputs"]}
        no_payload(raw,headers,header=False)
        strict_report,safe=strict_cases()
        mod_source='import cx.core;\nint main(){if(!cx_core_byte_in_range(255u)||cx_core_byte_in_range(256u))return 1;if(!cx_core_capacity_in_range(64)||cx_core_capacity_in_range(-1))return 2;return 42;}\n'
        mod=app("core-module-app",mod_source,"core-module",True)
        run,raw,q,c,l,t=invoke("module-run",module,mod,["run","--mode","ordinary-module","--offline"],42)
        assert len(c)==len(l)==len(t)==1
        assert f"--module-import=cx.core={m['bmi']}" in c[0]["argv"] and m["obj"] in l[0]["argv"]
        assert "--strict" not in c[0]["argv"] and "--sdk-component=core-headers" not in c[0]["argv"]
        mod_report=json.loads(run.stdout);mod_report=mod_report.get("data",mod_report)
        assert mod_report["nativeSdkModule"]["module"]=="cx.core"
        importer=mod_report["nativeModuleImport"]
        assert importer["accepted"] and importer["bodySafety"]=="unproved" and importer["safety"]=="ordinary-native"
        assert {x["name"] for x in importer["modules"]}=={"cx.core"} and importer["importedCalls"]==4
        run,raw,q,c,l,t=invoke("module-default-strict-refused",module,mod,["run","--offline"],None)
        assert not c and not l and not t
        print(json.dumps({"coreDefault":default,"headersSelected":selected_headers,"moduleSelected":selected_module,
            "ordinaryHeader":ordinary,"strictHeader":strict_report,"strictSafety":safe,"moduleRun":mod_report,"observations":observations}))
if __name__=="__main__":main()

