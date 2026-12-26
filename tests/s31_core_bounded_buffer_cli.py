#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual native fixed-array proof and bounded scalar Buffer resource execution."""
import argparse,json,subprocess,tempfile,time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
source=Path(__file__).resolve().parent;fixture=source/"fixtures/s31-bounded-buffer";support=source.parent/"support"
sdk=cxc.parent.parent/"sysroot"
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk}"]
observed={}
with tempfile.TemporaryDirectory(prefix="s31-core-buffer-") as tmp:
    root=Path(tmp)
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=60)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert q.returncode==expected,(label,q.returncode,q.stdout,q.stderr)
        return q
    def compile_source(name,strict):
        src=root/(name+".cpp");src.write_bytes((fixture/src.name).read_bytes())
        obj=root/(name+(".o" if strict else ".obj"));report=root/(name+".safety.jsonl")
        options=["--strict","--safety-report="+str(report)] if strict else []
        return src,obj,report,base+["-nostdinc","-nostdinc++","-I",support,*options,"-c",src,"-o",obj]
    def link_run(name,obj):
        exe=root/(name+".bin");facts=root/(name+".link.json")
        call(name+"-link",base+["--linker=cxclinker",obj,"--link-facts",facts,"-o",exe],0)
        row=json.loads(facts.read_text());proof=row["proof"]
        assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
        assert proof["executableBytes"]==exe.stat().st_size
        (out/facts.name).write_text(facts.read_text())
        call(name+"-execute",[exe],42)
    src,obj,report,argv=compile_source("strict-storage",True)
    call("strict-storage-compile",argv,0)
    events=[json.loads(line) for line in report.read_text().splitlines()]
    policy=next(row for row in events if row["kind"]=="policy")
    summary=next(row for row in events if row["kind"]=="summary")
    assert policy["backend"]=="native" and policy["mode"]==1 and policy["coreArrayScope"]=="native-core-fixed-array-v1"
    assert summary["accepted"] and summary["errors"]==0 and summary["unsafe"]==0
    for field in ("arrayAliasChecks","arrayLayoutChecks","arrayLifetimeChecks","arrayBoundsChecks","arrayReadChecks","arrayWriteChecks","arrayPhysicalRegions"):
        assert summary[field]>0,(field,summary)
    (out/report.name).write_text(report.read_text());link_run("strict-storage",obj)
    for name,code,line in (("strict-bounds","CX3001",4),("strict-dynamic","CX3003",4),
                           ("strict-uninitialized","CXN0001",3),("strict-escape","CX2004",4)):
        src,obj,report,argv=compile_source(name,True)
        q=call(name+"-rejected",argv,1);assert not obj.exists()
        events=[json.loads(line) for line in report.read_text().splitlines()]
        summary=next(row for row in events if row["kind"]=="summary")
        assert not summary["accepted"] and summary["errors"]>0
        diagnostics=[e for e in events if e["kind"]=="diagnostic" and e.get("code")==code and
                     e.get("line")==line and e.get("column",0)>0 and Path(e.get("file","")).name==src.name]
        assert diagnostics,(name,events,q.stderr)
        (out/report.name).write_text(report.read_text())
    src,obj,report,argv=compile_source("ordinary-buffer",False)
    call("ordinary-buffer-compile",argv,0);link_run("ordinary-buffer",obj)
(out/"observations.json").write_text(json.dumps(observed,indent=2)+"\n")
print("S31_CORE_BOUNDED_BUFFER_CLI_PASS cases="+str(len(observed)))
