#!/usr/bin/env python3
"""Actual local CPS selection; no installed material, compiler or network."""
import argparse,json,os,subprocess,tempfile,time
from pathlib import Path

p=argparse.ArgumentParser()
p.add_argument("--cx",required=True,type=Path)
p.add_argument("--directory",required=True,type=Path)
args=p.parse_args()
cx=args.cx.resolve(); evidence=args.directory.resolve();evidence.mkdir(parents=True,exist_ok=True)
results={}
with tempfile.TemporaryDirectory(prefix="s28-selection-",dir=evidence) as temp:
    root=Path(temp)
    def write(path,value):
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text(json.dumps(value)+"\n")
        return path
    def doc(name,components,**kwargs):
        return dict(name=name,cps_version="0.15",cps_path="@prefix@/cps",components=components,**kwargs)
    app=doc("App",{
        "entry":{"type":"interface","requires":[":left@@",":right@@"]},
        "left":{"type":"interface","requires":["Dep:api@Debug"]},
        "right":{"type":"interface","link_requires":["Dep:api@Debug"]},
        "unused":{"type":"interface","requires":["Missing:not-used"]}},version="1.0",
        configurations=["Debug","Release"],default_components=["entry"],
        requires={"Dep":{"version":">=1.0","components":["api"]},"Missing":None})
    def dependency(isa):
        return doc("Dep",{"api":{"type":"archive","includes":["@prefix@/include"],
            "configurations":{"Debug":{"location":"@prefix@/lib/debug.a"},
                              "Release":{"location":"@prefix@/lib/release.a"}}}},
            version="2.0",compat_version="1.0",platform={"isa":isa,"kernel":"linux"})
    appfile=write(root/"app/cps/App.cps",app)
    armfile=write(root/"arm/cps/Dep.cps",dependency("aarch64"))
    xfile=write(root/"x64/cps/Dep.cps",dependency("AMD64"))
    target=write(root/"target.json",{"kernel":"Linux","isa":"x86_64"})
    opts=["--from",appfile,"--package-file",armfile,"--package-file",xfile,
          "--platform",target,"--component","App:entry@Debug"]
    env=dict(os.environ);env["CPS_PATH"]=str(root/"ambient-unused")
    def run(label,options,code=None):
        start=time.monotonic_ns()
        q=subprocess.run([str(cx),"interop","cps","resolve",*map(str,options),"--json"],cwd=root,env=env,
                         capture_output=True,text=True,timeout=20)
        row={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,
             "stdout":q.stdout,"stderr":q.stderr}
        results[label]=row
        if code is not None:
            assert q.returncode!=0 and code in q.stderr+q.stdout,(label,q.returncode,q.stdout,q.stderr)
            return
        assert q.returncode==0,(label,q.returncode,q.stdout,q.stderr)
        value=json.loads(q.stdout);row["report"]=value
        assert value["metadataOnly"] is True and value["materialized"] is False and value["consumptionAllowed"] is False,value
        return value
    first=run("explicit-candidate-diamond",opts+["--component","App:left@Debug"])
    assert len(first["selected"])==4
    assert first["selected"][-1]["descriptor"]==str(xfile) and first["selected"][-1]["configuration"]=="Debug"
    assert first["usage"]["link_libraries"]==[str(root/"x64/lib/debug.a")]
    assert first["work"]["componentSelections"]==4 and first["work"]["componentSelectionReuses"]==4,first["work"]
    assert first["work"]["platformChecks"]==3 and first["work"]["platformReuses"]==4,first["work"]
    assert first["work"]["referenceVisits"]==6 and first["work"]["dependencyEdges"]==4,first["work"]
    assert len(first["modelInputs"])==3 and not (root/"x64/lib/debug.a").exists()
    write(target,{"kernel":"linux","isa":"aarch64"})
    arm=run("actual-explicit-arm-metadata",opts)
    assert arm["selected"][-1]["descriptor"]==str(armfile)
    write(target,{})
    run("missing-required-target",opts,"platform.target_missing")
    write(target,{"kernel":"linux","isa":"x86_64","c_runtime":"gnu"})
    run("legacy-target-key",opts,"platform.unsupported")
    write(target,{"kernel":"linux","isa":7})
    run("invalid-target-field",opts,"platform.type")
    write(target,{"kernel":"linux","isa":"x86_64"})
    explicit_runtime=dependency("x86_64")
    explicit_runtime["platform"]["cpp_runtime_vendor"]="gnu"
    write(xfile,explicit_runtime)
    run("runtime-not-inferred",opts,"platform.target_missing")
    write(target,{"kernel":"linux","isa":"x86_64","cpp_runtime_vendor":"GNU"})
    supplied=run("runtime-explicit-metadata",opts)
    assert supplied["selected"][-1]["descriptor"]==str(xfile)
    write(xfile,dependency("AMD64"))
    write(target,{"kernel":"linux","isa":"x86_64"})
    run("missing-supplied-dependency",["--from",appfile,"--platform",target,"--component","App:entry@Debug"],"cps-missing-package")
    config_opts=opts[:-1]+["App:entry@Missing"]
    run("unknown-explicit-configuration",config_opts,"configuration-not-found")
    app["components"]["left"]["requires"]=[":entry@@"]
    write(appfile,app)
    run("configuration-cycle",opts,"cps-cycle")
    app["components"]["left"]["requires"]=[]
    write(appfile,app)
    link=run("link-only-use",opts)
    assert link["selected"][-1]["compile"] is False and link["selected"][-1]["link"] is True
    assert not link["usage"]["includes"]
    app["components"]["left"]["requires"]=["Dep:api@Debug"]
    write(appfile,app)
    restored=run("restored-selection",opts+["--component","App:left@Debug"])
    assert restored["selected"]==first["selected"] and restored["work"]==first["work"]
(evidence/"observations.json").write_text(json.dumps(results,indent=2)+"\n")
print("CPS_S28_SELECTION_CLI_PASS cases="+str(len(results)))
