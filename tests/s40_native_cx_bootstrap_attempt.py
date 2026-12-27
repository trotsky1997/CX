#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe the real CX product Native Strict bootstrap attempt, never a toy."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import time
import tomllib

from s01_native_first_dogfood_cli import absolute,exec_receipts


def manifest_config(source):
    with (source/"packages/cx/cx.toml").open("rb") as f:
        return tomllib.load(f)


def source_rows(source, target, cfg):
    native=cfg.get("native",{})
    rows=[];seen=set()
    for relative in native.get("sources",[]):
        if not isinstance(relative,str) or not relative or Path(relative).is_absolute():
            raise ValueError("invalid authored source path")
        full=(source/relative).resolve()
        if not full.is_relative_to(source) or full in seen:
            raise ValueError("duplicate/outside source in selected package")
        seen.add(full)
        rows.append({"id":f"tu/{target}/{relative}","target":target,"source":str(full),
                     "present":full.is_file()})
    return rows


def root_inventory(source):
    cfg=manifest_config(source)
    return {"kind":"authored-root-manifest-only","complete":False,"root":"cx",
            "packages":{"cx":{"path":"packages/cx","edition":cfg["package"]["cpp"],
                "requires":cfg.get("requires",{}),"modules":cfg["native"].get("modules",False),
                "declaredDependencies":cfg.get("dependencies",{}),"sourceCount":len(cfg["native"]["sources"])}},
            "actions":source_rows(source,"cx",cfg)}


def plan_inventory(source,plan):
    """Selected package declaration inventory, not a completed compile DAG."""
    if (not isinstance(plan,dict) or plan.get("format")!="cx-plan/1" or
        plan.get("status")!="planned" or plan.get("roots")!=["cx"]):
        return root_inventory(source)
    packages=plan.get("packages")
    order=plan.get("order")
    if not isinstance(packages,dict) or not isinstance(order,list) or len(order)!=len(set(order)) or set(order)!=set(packages):
        return root_inventory(source)
    actions=[];selected={};complete=True
    for target in order:
        package=packages[target]
        cfg=package.get("config",{})
        native=cfg.get("native")
        path=(source/package["path"]).resolve()
        if not path.is_relative_to(source) or package.get("registry") is not None:
            complete=False
        if not isinstance(native,dict) or not isinstance(native.get("sources"),list):
            complete=False
            native={}
        try:
            rows=source_rows(source,target,{"native":native})
        except ValueError:
            rows=[];complete=False
        if not rows or any(not row["present"] for row in rows):complete=False
        actions.extend(rows)
        selected[target]={"path":package["path"],"role":package.get("role"),
            "edition":cfg.get("cpp"),"kind":native.get("kind"),"modules":native.get("modules",False),
            "requires":cfg.get("requires",{}),"dependencies":package.get("dependencies",[]),
            "buildDependencies":package.get("buildDependencies",[]),
            "devDependencies":package.get("devDependencies",[]),
            "privateDependencies":package.get("privateDependencies",[]),
            "sourceCount":len(rows),"generate":cfg.get("generate",{})}
    return {"kind":"canonical-cx-package-plan","complete":complete,"root":"cx",
            "packages":selected,"actions":actions,"target":plan.get("target"),
            "order":order,"packageActionGraph":plan.get("packageActionGraph")}


def project_include_arguments(source,common):
    """Preserve authored include kind, physically confine project paths."""
    args=[]
    for key,flag in (("includes","-I"),("system-includes","-isystem")):
        for rel in common.get(key,[]):
            if not isinstance(rel,str) or not rel or Path(rel).is_absolute() or ".." in Path(rel).parts:
                raise ValueError("include must be an explicit project-owned directory")
            named=source/rel
            inc=named.resolve(strict=True)
            if inc!=named or not inc.is_relative_to(source) or not inc.is_dir():
                raise ValueError("include must be a canonical project-owned directory")
            args.extend([flag,inc])
    return args


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",required=True,type=Path,help="actual pre-existing orchestrator seed, not the product")
    p.add_argument("--cxc",required=True,type=Path,help="actual selected Native CXC SDK driver")
    p.add_argument("--source",required=True,type=Path,help="exact CX own-source workspace")
    p.add_argument("--work",required=True,type=Path,help="new private entry-probe work directory")
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    p.add_argument("--entry-only",action="store_true",
                   help="repeat only the affected original-source probe after project include adaptation")
    p.add_argument("--entry-sdk-component", choices=["freestanding-headers","freestanding-runtime"],
                   help="explicit selected Native-owned freestanding SDK entry diagnostic only")
    a=p.parse_args()
    if a.entry_sdk_component and not a.entry_only:
        p.error("--entry-sdk-component requires --entry-only")
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);source=a.source.resolve(strict=True)
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    assert cx.is_file() and cxc.is_file() and cxc.name=="cxc" and cxc.parent.name=="bin"
    assert (source/"cx.toml").is_file() and (source/"src/main.cpp").is_file()
    a.work.mkdir(parents=True,exist_ok=False);a.receipts.mkdir(parents=True,exist_ok=False)
    work=a.work.resolve();receipts=a.receipts.resolve()
    assert not work.is_relative_to(cxc.parent.parent) and not receipts.is_relative_to(cxc.parent.parent)
    # Only selected Native SDK executables are visible as compiler tools.
    # The seed itself is an explicit absolute path, never a produced binary.
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C","PATH":str(cxc.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH",
                "CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    def action(label,argv,cwd):
        trace=receipts/(label+".trace")
        before=time.monotonic_ns()
        r=subprocess.run([str(tracer),"-f","-s","32768","-e","trace=execve,connect",
            "-o",str(trace),*map(str,argv)],cwd=cwd,env=env,capture_output=True,text=True,timeout=600)
        stdout=receipts/(label+".stdout");stderr=receipts/(label+".stderr")
        stdout.write_text(r.stdout);stderr.write_text(r.stderr)
        raw=trace.read_text();rows=exec_receipts(raw)
        assert rows and absolute(rows[0]["exe"],cwd)==Path(argv[0]),rows
        # This current Native attempt never permits a host compiler or
        # child tool fallback. Unexpected actual processes are retained
        # in the raw trace and prevent success.
        allowed={cx,cxc}
        unexpected=[row for row in rows if absolute(row["exe"],cwd) not in allowed]
        network=[line for line in raw.splitlines() if "connect(" in line and ("AF_INET" in line or "AF_INET6" in line)]
        compiles=[row for row in rows if absolute(row["exe"],cwd)==cxc and "-c" in row["argv"]]
        links=[row for row in rows if absolute(row["exe"],cwd)==cxc and "--linker=cxclinker" in row["argv"]]
        record={"argv":list(map(str,argv)),"cwd":str(cwd),"exitCode":r.returncode,
                "elapsedNs":time.monotonic_ns()-before,"stdout":str(stdout),"stderr":str(stderr),
                "trace":str(trace),"nativeCompiles":len(compiles),"nativeLinks":len(links),
                "unexpectedProcesses":unexpected,"externalConnectAttempts":network}
        return record,r
    def parsed(r):
        try:return json.loads(r.stdout)
        except json.JSONDecodeError:return {}
    if a.entry_only:
        plan_record=build_record=build_run=None
        inventory=root_inventory(source)
    else:
        plan_record,plan_run=action("cx-plan",[cx,"project","plan","--package","cx","--offline","--json"],source)
        plan=parsed(plan_run)
        inventory=plan_inventory(source,plan) if plan_run.returncode==0 else root_inventory(source)
        build_record,build_run=action("cx-build",[cx,"build","--package","cx","--offline","--json","-j","1"],source)
    observation={"schema":"cx-native-self-bootstrap-attempt/1","product":"cx","sourceRoot":str(source),
                 "seedCompiler":str(cxc),"seedCx":str(cx),"status":"blocked",
                 "plan":plan_record,"build":build_record,"entryProbe":None,"sourceInventory":inventory,
                 "attemptMode":"entry-only" if a.entry_only else "canonical-and-entry"}
    # The actual canonical build is the primary gate. If admission
    # blocks before a native compile, drive one original required own
    # source through the current independent Native compiler to isolate
    # the first concrete source/SDK obstacle. This does not weaken the
    # full manifest or pretend its missing features are implemented.
    if a.entry_only or (build_run.returncode!=0 and build_record["nativeCompiles"]==0):
        entry=source/"src/main.cpp"
        [entry_row]=[row for row in inventory["actions"] if row["target"]=="cx" and row["source"]==str(entry)]
        assert entry_row["present"]
        requested=manifest_config(source)
        config=requested["native"];common=config["common"]
        object_path=work/"cx-main.o";diagnostics=receipts/"entry.diagnostics.json";safety=receipts/"entry.safety.jsonl"
        args=[cxc,"--backend=native","--compile-device=cpu","--target=linux",
              f"-std=c++{requested['package']['cpp']}","--strict","-nostdinc","-nostdinc++",
              f"--sysroot={cxc.parent.parent/'sysroot'}","-O0","-fdiagnostics-color=never"]
        if a.entry_sdk_component:
            args.extend(["-ffreestanding","--sdk-component="+a.entry_sdk_component])
        args.extend(project_include_arguments(source,common))
        for define in common.get("defines",[]):args.append("-D"+define)
        # The actual required C++29 source and declared include/define
        # context are unchanged. This diagnostic probe deliberately uses
        # the currently supported Native command surface; the manifest's
        # still-required module/reflection/contracts gates are not waived.
        args.extend(["--diagnostic-facts="+str(diagnostics),"--safety-report="+str(safety),
                     "-c",entry,"-o",object_path])
        probe,_=action("entry",args,source)
        probe.update({"id":entry_row["id"],"target":"cx","source":str(entry),"object":str(object_path),
                      "diagnostics":str(diagnostics),"safety":str(safety),"objectExists":object_path.is_file(),
                      "scope":"original-required-entry-diagnostic-only",
                      "requiredManifestFeatures":requested.get("requires",{}),
                      "selectedDiagnosticSdkComponent":a.entry_sdk_component})
        observation["entryProbe"]=probe
    # Never count the already-existing seed, partial diagnostic object,
    # host CMake artifact or a success-looking exit alone as self-host.
    # A complete actual product will need its full selected-source proof,
    # native links and generated executable validation before promotion.
    observation["fullProductAccepted"]=False
    (receipts/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
    if not a.entry_only and build_run.returncode==0:
        raise RuntimeError("canonical build returned zero; complete own-source Native Strict/link/produced executable evidence still required")
    # Nonzero real blocked bootstrap, never a synthetic pass.
    return 1

if __name__=="__main__":raise SystemExit(main())
