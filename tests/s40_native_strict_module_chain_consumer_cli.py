#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Actual selected CX package/provider chain and combined Strict source proof.
import argparse,json,os,shutil,subprocess,tempfile,time
from pathlib import Path
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
p=argparse.ArgumentParser()
p.add_argument("--cx",required=True,type=Path);p.add_argument("--cxc",required=True,type=Path)
p.add_argument("--receipts",required=True,type=Path);p.add_argument("--strace",default="strace")
a=p.parse_args();cx=a.cx.resolve();cxc=a.cxc.resolve();out=a.receipts.resolve()
out.mkdir(parents=True,exist_ok=True)
fixture=Path(__file__).resolve().parent/"fixtures/s25-native-module-batch"
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
results=[]
with tempfile.TemporaryDirectory(prefix="s40-chain-consumer-") as tmp:
    root=Path(tmp).resolve();shutil.copytree(fixture,root,dirs_exist_ok=True)
    leaf=root/"alpha/provider.cppm";bridge=root/"beta/provider.cppm";main=root/"app/main.cpp"
    leaf_manifest=root/"alpha/cx.toml";bridge_manifest=root/"beta/cx.toml";app_manifest=root/"app/cx.toml"
    app_manifest.write_text(app_manifest.read_text().replace('alpha = "workspace"\n','',1))
    bridge_manifest.write_text(bridge_manifest.read_text()+'\n[dependencies]\nalpha = "workspace"\n')
    bridge.write_text('export module sample_beta;\nimport sample_alpha;\nexport extern "C" int beta_choose(int input) noexcept {return alpha_choose(input);}\n')
    main.write_text('import sample_beta;\nint main(){if(beta_choose(7)!=19)return 1;if(beta_choose(8)!=17)return 2;return 42;}\n')
    def invoke(name,command,expected,scans,groups,links,runs,reason=""):
        trace=out/(name+".trace");start=time.monotonic_ns()
        proc=subprocess.run([a.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),
             str(cx),"--json",command,"-p","app","--offline"],cwd=root,env=env,capture_output=True,text=True,timeout=120)
        elapsed=time.monotonic_ns()-start
        (out/(name+".stdout")).write_text(proc.stdout);(out/(name+".stderr")).write_text(proc.stderr)
        assert proc.returncode==expected,(name,proc)
        if reason: assert reason in proc.stderr,(name,proc.stderr)
        raw=trace.read_text();rows=[l for l in raw.splitlines() if 'execve("'+str(cxc)+'"' in l]
        actual=[sum(flag in l for l in rows) for flag in ('"-fdeps-format=p1689r5"','"--strict-module-program=','"--linker=cxclinker"')]
        actual.append(sum("execve(" in l and 'execve("'+str(root) in l for l in raw.splitlines()))
        assert actual==[scans,groups,links,runs],(name,raw)
        assert not any('"--module-import=' in l or '"--module-provider=' in l or '"--module-batch=' in l for l in rows)
        assert not any("connect(" in l and ("AF_INET" in l or "AF_INET6" in l) for l in raw.splitlines())
        doc=json.loads(proc.stdout);data=doc.get("data",doc)
        results.append({"name":name,"rc":proc.returncode,"elapsedNs":elapsed,"scans":scans,"groupCompiles":groups,"links":links,"targetRuns":runs})
        return data
    def verify(data):
        graph=data["nativeModuleGraph"];group=data["nativeStrictModuleProgram"];own=data["nativeOwnership"]
        assert data["moduleImportMode"]=="strict-closed-source" and graph["accepted"] and graph["graphValidated"]
        assert graph["bodySafety"]=="proved-closed-source" and graph["dependentProviders"]
        assert graph["compileOrder"]==own["sources"]==list(map(str,[leaf,bridge,main]))
        assert graph["plannedUnits"]==graph["scannedUnits"]==3 and graph["providers"]==graph["dependencyEdges"]==2
        assert group["chainScope"]=="native-strict-module-chain-v1" and group["providerImportEdges"]==group["providerImportedCalls"]==1
        assert group["interfaceRecords"]==group["interfaceReads"]==group["interfaceReuses"]==group["typedBindings"]==2
        assert group["importedCalls"]==own["work"]["crossUnitEdges"]==3
        assert group["units"][1]["module"]=="sample_beta" and group["units"][1]["imports"]==["sample_alpha"]
        assert group["units"][1]["typedBindings"]==group["units"][1]["importedCalls"]==1
        files={k:Path(v) if Path(v).is_absolute() else root/v for k,v in data["outputs"].items()}
        assert files["object"].read_bytes()[:4]==b"\x7fELF" and files["object"].stat().st_size==own["objectBytes"]
        assert json.loads(files["ownership"].read_text())==own
        safety=Path(str(files["object"])+".native-safety.jsonl")
        proof=[json.loads(x) for x in safety.read_text().splitlines()][-1]
        assert proof["accepted"] and all(proof[k] for k in ("validatedLowIR","validatedMachine","validatedABI","validatedObject"))
        link=next(iter(data.get("build",data)["linkDetails"].values()))["nativeLink"]
        accepted_link_facts(link,files["app"].read_bytes(),1,0);sdk_link_proof(link,cxc.parent.parent,0)
        return {p:p.read_bytes() for p in [*files.values(),safety]}
    data=invoke("build","build",0,3,1,1,0);verify(data)
    data=invoke("run","run",42,3,1,1,1);saved=verify(data)
    parent=next(iter(saved)).parent.parent;prior=set(parent.iterdir())
    initial={p:p.read_text() for p in (leaf,bridge,main,leaf_manifest)}
    for name,file,new,scans,groups,reason in (
      ("package-cycle",leaf_manifest,initial[leaf_manifest]+'\n[dependencies]\nbeta = "workspace"\n',0,0,"package dependency cycle"),
      ("undeclared-direct",main,'import sample_alpha;\n'+initial[main],3,0,"without a public direct dependency"),
      ("missing-provider-import",bridge,initial[bridge].replace("import sample_alpha;\n",""),3,0,"observe exactly its selected direct provider set"),
      ("transitive-private",main,initial[main].replace("beta_choose(7)","alpha_choose(7)",1),3,1,"undeclared function name"),
      ("reexport",bridge,initial[bridge].replace("import sample_alpha;","export import sample_alpha;",1),3,1,"ordinary named import prefix declarations"),
      ("unsafe-leaf",leaf,initial[leaf].replace("return alpha_private(input);","int value;return value;",1),3,1,"CXN1003"),
    ):
        file.write_text(new);data=invoke(name,"run",1,scans,groups,0,0,reason)
        assert not data.get("outputs") and set(parent.iterdir())==prior and all(p.read_bytes()==v for p,v in saved.items()),name
        file.write_text(initial[file])
    data=invoke("restored","run",42,3,1,1,1);verify(data)
(out/"observations.json").write_text(json.dumps(results,indent=2))
print("S40_NATIVE_STRICT_MODULE_CHAIN_CONSUMER_PASS cases="+str(len(results)))
