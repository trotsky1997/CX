#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Trace the real CX package plan, build and linked product, independently of its seed."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import tomllib

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from native_bootstrap_evidence import (STAGES, cx_bootstrap_ledger, digest, observe_cx, read_json,
                                       ordinary_language_arguments, require, strict_sdk_digest, trace_summary)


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


def build_command(cx,stage,jobs,*,rebuild=True):
    command=[cx,"build","--package","cx","--offline","--json","-j",str(jobs)]
    if stage not in STAGES:
        raise ValueError("unknown bootstrap stage")
    command.extend(["--mode","ordinary-native" if stage=="S40" else "compile",
                    "--bootstrap-stage",stage,"--compiler","cxc","--compile-device","cpu"])
    if rebuild or stage=="S40strict":command.extend(["--rebuild","--diagnostic-facts"])
    return command


def traced_action(cxc,abi,runner,tracer,receipts,timeout,*,seccomp_bpf=False):
    # Only selected Native SDK executables are visible as compiler tools.
    # The seed itself is an explicit absolute path, never a produced binary.
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C","PATH":str(cxc.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH",
                "CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH","LD_PRELOAD",
                "CX_NATIVE_ABI_FILE","HTTP_PROXY","HTTPS_PROXY","ALL_PROXY","http_proxy","https_proxy","all_proxy"):
        env.pop(key,None)
    if abi:env["CX_NATIVE_ABI_FILE"]=str(abi)
    def action(label,argv,cwd):
        trace=receipts/(label+".trace")
        before=time.monotonic_ns()
        timed_out=False
        filtering=["--seccomp-bpf"] if seccomp_bpf else []
        command=[*runner,str(tracer),*filtering,"-f","-s","262144","-e","trace=execve,execveat,connect,chdir",
                 "-o",str(trace),*map(str,argv)]
        try:
            r=subprocess.run(command,cwd=cwd,env=env,capture_output=True,timeout=timeout)
        except subprocess.TimeoutExpired as error:
            timed_out=True
            r=subprocess.CompletedProcess(command,124,error.stdout or b"",error.stderr or b"")
        stdout=receipts/(label+".stdout");stderr=receipts/(label+".stderr")
        stdout.write_bytes(r.stdout);stderr.write_bytes(r.stderr)
        record={"argv":list(map(str,argv)),"cwd":str(cwd),"exitCode":r.returncode,
                "elapsedNs":time.monotonic_ns()-before,"stdout":str(stdout),"stderr":str(stderr),
                "timedOut":timed_out,"stdoutSha256":digest(stdout),"stderrSha256":digest(stderr)}
        summary,_,_=trace_summary(trace,record["argv"],cwd,cxc)
        record.update(summary)
        return record,r
    return action


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",required=True,type=Path,help="actual pre-existing orchestrator seed, not the product")
    p.add_argument("--cxc",required=True,type=Path,help="actual selected Native CXC SDK driver")
    p.add_argument("--source",required=True,type=Path,help="exact CX own-source workspace")
    p.add_argument("--work",required=True,type=Path,help="new private entry-probe work directory")
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    p.add_argument("--seccomp-bpf",action="store_true",help="filter the traced syscall set in Linux")
    p.add_argument("--stage",choices=STAGES,default="S40")
    p.add_argument("--abi-file",type=Path,default=os.environ.get("CX_NATIVE_ABI_FILE"),
                   help="absolute cx.native-linux-abi.v1 descriptor for the canonical CX build")
    p.add_argument("--runner",type=Path,help="optional Linux launcher forwarding cwd and selected environment")
    p.add_argument("--jobs",type=int,choices=range(1,65),default=2,metavar="N")
    p.add_argument("--timeout",type=int,default=7200,help="wall-clock budget in seconds per traced action")
    p.add_argument("--entry-only",action="store_true",
                   help="repeat only the affected original-source probe after project include adaptation")
    p.add_argument("--entry-sdk-component", choices=["freestanding-headers","freestanding-runtime"],
                   help="explicit selected Native-owned freestanding SDK entry diagnostic only")
    a=p.parse_args()
    if a.entry_sdk_component and not a.entry_only:
        p.error("--entry-sdk-component requires --entry-only")
    if a.timeout<=0:
        p.error("--timeout must be positive")
    if not a.abi_file and not a.entry_only:
        p.error("the canonical build needs --abi-file or CX_NATIVE_ABI_FILE")
    if a.abi_file and not a.abi_file.is_absolute():
        p.error("--abi-file must be an absolute path")
    abi=a.abi_file.resolve(strict=True) if a.abi_file else None
    if a.stage=="S40strict" and abi!=a.abi_file:
        p.error("Strict ABI descriptor must be a physical path")
    runner=[str(a.runner.resolve(strict=True))] if a.runner else []
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);source=a.source.resolve(strict=True)
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    require(cx.is_file() and cxc.is_file() and cxc.name=="cxc" and cxc.parent.name=="bin","missing seed or SDK driver")
    require((source/"cx.toml").is_file() and (source/"src/main.cpp").is_file(),"not a CX own-source workspace")
    require(all(not d.resolve().is_relative_to(cxc.parent.parent) for d in (a.work,a.receipts)),
            "work and receipts must be outside the SDK")
    a.work.mkdir(parents=True,exist_ok=False);a.receipts.mkdir(parents=True,exist_ok=False)
    work=a.work.resolve();receipts=a.receipts.resolve()
    action=traced_action(cxc,abi,runner,tracer,receipts,a.timeout,seccomp_bpf=a.seccomp_bpf)
    def parsed(r):
        try:return json.loads(r.stdout)
        except json.JSONDecodeError:return {}
    strict_inputs={}
    if a.stage=="S40strict" and not a.entry_only:
        strict_inputs={"seedCompilerSha256":digest(cxc),"seedCxSha256":digest(cx),
                       "sdkSha256":strict_sdk_digest(cxc.parent.parent)}
    if a.entry_only:
        plan_record=build_record=build_run=None
        inventory=root_inventory(source)
    else:
        plan_record,plan_run=action("cx-plan",[cx,"project","plan","--package","cx","--offline","--json"],source)
        plan=parsed(plan_run)
        inventory=plan_inventory(source,plan) if plan_run.returncode==0 else root_inventory(source)
        build_record,build_run=action("cx-build",build_command(cx,a.stage,a.jobs),source)
    observation={"schema":"cx-native-self-bootstrap-attempt/2","stage":a.stage,"safety":STAGES[a.stage],
                 "product":"cx","sourceRoot":str(source),
                 "seedCompiler":str(cxc),"seedCx":str(cx),"status":"blocked",
                 "plan":plan_record,"build":build_record,"entryProbe":None,"sourceInventory":inventory,
                 "attemptMode":"entry-only" if a.entry_only else "canonical-and-entry","fullProductAccepted":False}
    observation.update(strict_inputs)
    if abi:observation.update(abiFile=str(abi),abiSha256=digest(abi))
    # The actual canonical build is the primary gate. If admission
    # blocks before a native compile, drive one original required own
    # source through the current independent Native compiler to isolate
    # the first concrete source/SDK obstacle. This does not weaken the
    # full manifest or pretend its missing features are implemented.
    # A blocked importer can have a valid zero-length compile prefix.
    # Preserve its stage record instead of replacing it with an entry probe.
    safety_event=parsed(build_run).get("safety") if a.stage=="S40strict" and not a.entry_only else None
    already_attempted=isinstance(safety_event,dict) and "nativeStrictBootstrap" in safety_event
    if a.entry_only or (not already_attempted and build_run.returncode!=0 and build_record["nativeCompiles"]==0):
        entry=source/"src/main.cpp"
        [entry_row]=[row for row in inventory["actions"] if row["target"]=="cx" and row["source"]==str(entry)]
        assert entry_row["present"]
        requested=manifest_config(source)
        config=requested["native"];common=config["common"]
        object_path=work/"cx-main.o";diagnostics=receipts/"entry.diagnostics.json";safety=receipts/"entry.safety.jsonl"
        args=[cxc,"--backend=native","--compile-device=cpu","--target=linux",
              f"-std=c++{requested['package']['cpp']}","-nostdinc","-nostdinc++",
              f"--sysroot={cxc.parent.parent/'sysroot'}","-O0","-fdiagnostics-color=never"]
        component=a.entry_sdk_component or "freestanding-runtime"
        if component:
            args.extend(["-ffreestanding","--sdk-component="+component])
        if a.stage=="S40strict":
            dependency=receipts/"entry.dependencies.json"
            args.extend(["--strict","--safety-report="+str(safety),"--dependency-facts="+str(dependency)])
        if abi or a.stage=="S40strict":
            args.extend(ordinary_language_arguments(requested.get("requires",{})))
        if abi:
            args.extend("-I"+path for path in read_json(abi)["includeDirectories"])
        args.extend(project_include_arguments(source,common))
        for define in common.get("defines",[]):args.append("-D"+define)
        # The actual required C++29 source and declared include/define
        # context are unchanged. This diagnostic probe deliberately uses
        # the currently supported Native command surface; the manifest's
        # still-required module/reflection/contracts gates are not waived.
        args.extend(["--diagnostic-facts="+str(diagnostics),"-c",entry,"-o",object_path])
        probe,_=action("entry",args,source)
        probe.update({"id":entry_row["id"],"target":"cx","source":str(entry),"object":str(object_path),
                      "diagnostics":str(diagnostics),"objectExists":object_path.is_file(),
                      "scope":"original-required-entry-diagnostic-only",
                      "requiredManifestFeatures":requested.get("requires",{}),
                      "selectedDiagnosticSdkComponent":component})
        if a.stage=="S40strict":probe.update(safety=str(safety),dependencyFacts=str(dependency))
        observation["entryProbe"]=probe
    if not a.entry_only and build_run.returncode==0 and a.stage=="S40":
        try:
            closure=cx_bootstrap_ledger(observation)
            observation["nativeClosure"]=closure
            # Validate all physical objects and the link before invoking
            # anything produced by the build. Never execute the seed here.
            before=observe_cx(observation)["entryObservation"]
            require(before["linked"] and not before["executed"],"incomplete pre-execution proof")
            version,_=action("cx-product",[Path(before["output"]),"--version"],source)
            observation["productExecution"]=version
            if version["exitCode"]==0:
                completed=dict(observation,nativeClosure=dict(closure,execution=version),
                               fullProductAccepted=True,status="produced")
                require(observe_cx(completed)["accepted"],"CX execution could not be confirmed")
                observation=completed
        except (KeyError,TypeError,OSError,ValueError) as error:
            observation["verificationError"]=str(error)
            observation.pop("nativeClosure",None)
    (receipts/"observation.json").write_text(json.dumps(observation,separators=(",",":"))+"\n")
    print(json.dumps({k:v for k,v in observation.items() if k not in ("nativeClosure","sourceInventory")}))
    return 0 if observation["fullProductAccepted"] else 1

if __name__=="__main__":raise SystemExit(main())
