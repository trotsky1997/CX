#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Actual Native Strict module group CX build, run, and no-stale rejection.
import argparse,json,os,shutil,subprocess,tempfile,time
from pathlib import Path
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
p=argparse.ArgumentParser()
p.add_argument("--cx",required=True,type=Path);p.add_argument("--cxc",required=True,type=Path)
p.add_argument("--receipts",required=True,type=Path);p.add_argument("--strace",default="strace")
a=p.parse_args(); cx=a.cx.resolve(); cxc=a.cxc.resolve(); out=a.receipts.resolve()
out.mkdir(parents=True,exist_ok=True)
fixtures=Path(__file__).resolve().parent/"fixtures"
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
results=[]
def invoke(root,name,command,expected,scan_count,compiled,linked,executed):
    trace=out/(name+".trace");start=time.monotonic_ns()
    run=subprocess.run([a.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),
        str(cx),"--json",command,"-p","app","--offline"],cwd=root,env=env,capture_output=True,text=True,timeout=120)
    elapsed=time.monotonic_ns()-start
    (out/(name+".stdout")).write_text(run.stdout);(out/(name+".stderr")).write_text(run.stderr)
    assert run.returncode==expected,(name,run)
    raw=trace.read_text()
    rows=[l for l in raw.splitlines() if 'execve("' + str(cxc) + '"' in l]
    scans=[l for l in rows if '"-fdeps-format=p1689r5"' in l]
    groups=[l for l in rows if '"--strict-module-program=' in l]
    links=[l for l in rows if '"--linker=cxclinker"' in l]
    others=[l for l in raw.splitlines() if "execve(" in l and 'execve("'+str(root) in l]
    assert len(scans)==scan_count and len(groups)==compiled and len(links)==linked,(name,raw)
    assert len(others)==executed,(name,raw)
    assert not any('"--module-import=' in l or '"--module-provider=' in l or '"--module-batch=' in l for l in rows)
    assert not any("connect(" in l and ("AF_INET" in l or "AF_INET6" in l) for l in raw.splitlines())
    doc=json.loads(run.stdout);data=doc.get("data",doc)
    results.append({"name":name,"rc":run.returncode,"elapsedNs":elapsed,"scans":len(scans),
                    "groupCompiles":len(groups),"links":len(links),"targetRuns":len(others)})
    return data
def verify(data,root,providers,calls):
    group=data["nativeStrictModuleProgram"]; graph=data["nativeModuleGraph"]
    assert data["moduleImportMode"]=="strict-closed-source"
    assert graph["graphValidated"] and graph["accepted"] and graph["bodySafety"]=="proved-closed-source"
    assert graph["plannedUnits"]==graph["scannedUnits"]==providers+1 and graph["providers"]==providers
    assert group["providerUnits"]==group["interfaceReads"]==group["interfaceRecords"]==group["typedBindings"]==providers
    assert group["importerUnits"]==1 and group["importedCalls"]==calls and group["interfaceReuses"]==providers
    ownership=data["nativeOwnership"]
    assert ownership["accepted"] and ownership["bodySafety"]=="proved-closed-source" and ownership["work"]["crossUnitEdges"]==calls
    files={k:Path(v) if Path(v).is_absolute() else root/v for k,v in data["outputs"].items()}
    assert set(files)=={"app","object","manifest","ownership"} and all(v.is_file() for v in files.values())
    assert files["object"].read_bytes()[:4]==b"\x7fELF" and files["object"].stat().st_size==ownership["objectBytes"]
    assert json.loads(files["ownership"].read_text())==ownership
    safe=Path(str(files["object"])+".native-safety.jsonl")
    rows=[json.loads(l) for l in safe.read_text().splitlines()]
    assert rows[-1]["accepted"] and all(rows[-1][k] for k in ("validatedLowIR","validatedMachine","validatedABI","validatedObject"))
    link=next(iter((data.get("build",data))["linkDetails"].values()))["nativeLink"]
    accepted_link_facts(link,files["app"].read_bytes(),1,0)
    sdk_link_proof(link,cxc.parent.parent,0)
    return {v:v.read_bytes() for v in [*files.values(),safe]}
with tempfile.TemporaryDirectory(prefix="s40-native-strict-consumer-") as tmp:
    root=Path(tmp).resolve();shutil.copytree(fixtures/"s25-native-module-batch",root,dirs_exist_ok=True)
    data=invoke(root,"build","build",0,3,1,1,0);verify(data,root,2,4)
    data=invoke(root,"run","run",42,3,1,1,1);saved=verify(data,root,2,4)
    parent=next(iter(saved)).parent.parent;previous=set(parent.iterdir())
    main=root/"app/main.cpp";provider=root/"alpha/provider.cppm"
    oldmain=main.read_text();oldprovider=provider.read_text()
    for name,file,text,compiles in (
      ("unknown",main,oldmain.replace("import sample_beta;","import unknown_beta;",1),0),
      ("missing-selected",main,oldmain.replace("import sample_beta;","",1),0),
      ("private",main,oldmain.replace("alpha_choose(7)","alpha_private(7)",1),1),
      ("unsafe-provider",provider,oldprovider.replace("return alpha_private(input);","int value;return value;",1),1),
    ):
        original=file.read_text();file.write_text(text)
        data=invoke(root,name,"run",1,3,compiles,0,0)
        assert not data.get("outputs"),(name,data)
        assert set(parent.iterdir())==previous and all(p.read_bytes()==v for p,v in saved.items()),name
        file.write_text(original)
    data=invoke(root,"restored","run",42,3,1,1,1);verify(data,root,2,4)
with tempfile.TemporaryDirectory(prefix="s40-native-strict-single-") as tmp:
    root=Path(tmp).resolve();shutil.copytree(fixtures/"s18-native-importer",root,dirs_exist_ok=True)
    data=invoke(root,"single-provider","run",42,2,1,1,1);verify(data,root,1,2)
(out/"observations.json").write_text(json.dumps(results,indent=2))
print("S40_NATIVE_STRICT_MODULE_CONSUMER_PASS cases="+str(len(results)))
