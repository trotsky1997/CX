#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual full own-production Native Strict build admission; never certify a seed or subset."""
import argparse,json,os,shutil,subprocess,time,tomllib
from pathlib import Path
from s01_native_first_dogfood_cli import exec_receipts,absolute

def production_manifest(root,package):
    workspace=tomllib.loads((root/"cx.toml").read_text())
    members=workspace["workspace"]["members"]
    visited=set();packages={}
    def add(name):
        if name in visited:return
        visited.add(name)
        path=(root/members[name]/"cx.toml").resolve(strict=True)
        assert path.is_relative_to(root)
        doc=tomllib.loads(path.read_text());native=doc.get("native",{})
        sources=native.get("sources",[])
        assert isinstance(sources,list)
        paths=[root/x for x in sources]
        packages[name]={"manifest":str(path),"edition":doc.get("package",{}).get("cpp"),
                        "kind":native.get("kind"),"modules":native.get("modules"),
                        "requires":doc.get("requires",{}),"dependencies":doc.get("dependencies",{}),
                        "sources":sources,"declaredSourceCount":len(sources),
                        "missingDeclaredFiles":[str(p) for p in paths if not p.is_file()],
                        "nativeFields":sorted(native),"common":native.get("common",{})}
        for dep,value in doc.get("dependencies",{}).items():
            if value=="workspace" and dep in members:add(dep)
    add(package)
    return {"root":str(root),"rootPackage":package,"declaredPackages":packages,
            "declaredSourceEntries":sum(p["declaredSourceCount"] for p in packages.values())}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("cx","cxc","cx-root","cxc-root","receipts"):
        p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--strace",default="strace")
    p.add_argument("--only-product",choices=("cxc","cx"),help="avoid repeating a canonical request already covered by another actual stage gate")
    a=p.parse_args();cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True)
    roots={"cxc":a.cxc_root.resolve(strict=True),"cx":a.cx_root.resolve(strict=True)}
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C","PATH":str(cxc.parent)}
    for key in ("HTTP_PROXY","HTTPS_PROXY","ALL_PROXY","http_proxy","https_proxy","all_proxy",
                "CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH",
                "CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    records=[]
    for package in ((a.only_product,) if a.only_product else ("cxc","cx")):
        root=roots[package]
        inventory=production_manifest(root,package)
        (out/(package+"-declared-production.json")).write_text(json.dumps(inventory,indent=2)+"\n")
        trace=out/(package+"-canonical-strict.trace")
        cmd=[str(tracer),"-f","-s","32768","-e","trace=execve,connect","-o",str(trace),str(cx),
             "build","-p",package,"--offline","--mode","strict-program","-j1","--json"]
        start=time.monotonic_ns()
        result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,text=True,timeout=600)
        elapsed=time.monotonic_ns()-start
        (out/(package+"-canonical-strict.stdout")).write_text(result.stdout)
        (out/(package+"-canonical-strict.stderr")).write_text(result.stderr)
        raw=trace.read_text();rows=exec_receipts(raw)
        processes=[{"exe":str(absolute(row["exe"],root)),"argv":row["argv"]} for row in rows]
        compiles=[x for x in processes if x["exe"]==str(cxc) and "-c" in x["argv"]]
        links=[x for x in processes if x["exe"]==str(cxc) and "--linker=cxclinker" in x["argv"]]
        disallowed=[x for x in processes if x["exe"] not in (str(cx),str(cxc))]
        internet=[line for line in raw.splitlines() if "connect(" in line and ("AF_INET" in line or "AF_INET6" in line)]
        try:report=json.loads(result.stdout)
        except json.JSONDecodeError:report=None
        record={"package":package,"command":cmd,"exit":result.returncode,"elapsedNs":elapsed,
            "declaredPackages":len(inventory["declaredPackages"]),"declaredSourceEntries":inventory["declaredSourceEntries"],
            "rootDeclaredSources":inventory["declaredPackages"][package]["declaredSourceCount"],
            "nativeCompileAttempts":len(compiles),"internalLinkAttempts":len(links),
            "actualProcesses":processes,"foreignProcesses":disallowed,"ipConnects":internet,
            "report":report,"buildAccepted":result.returncode==0 and not disallowed and not internet}
        records.append(record)
        print(json.dumps(record),flush=True)
    # Both canonical requests must really compile/link complete manifests before
    # any generation can advance. No generic executable or seed may be counted.
    blocked=any(not r["buildAccepted"] for r in records)
    status={"status":"blocked" if blocked else "generation1-needs-full-artifact-certification",
            "selectedScope":a.only_product or "both",
            "actualCanonicalRequests":records,"certifiedNativeGenerations":0,
            "hostSeedCounted":False,"representativeSubsetCounted":False}
    (out/"canonical-gate.json").write_text(json.dumps(status,indent=2)+"\n")
    return 1 if blocked else 2
if __name__=="__main__":raise SystemExit(main())
