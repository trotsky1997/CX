#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Multiple actual PUBLIC primary interfaces in one selected provider package.
import argparse,json,os,shutil,subprocess,tempfile,time
from pathlib import Path
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
p=argparse.ArgumentParser()
p.add_argument("--cx",required=True,type=Path);p.add_argument("--cxc",required=True,type=Path)
p.add_argument("--receipts",required=True,type=Path);p.add_argument("--strace",default="strace")
a=p.parse_args();cx=a.cx.resolve();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
fixture=Path(__file__).resolve().parent/"fixtures/s25-native-module-batch"
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"};results=[]
with tempfile.TemporaryDirectory(prefix="s40-multi-primary-") as tmp:
    root=Path(tmp).resolve();shutil.copytree(fixture,root,dirs_exist_ok=True)
    alpha=root/"alpha/provider.cppm";extra=root/"alpha/extra.cppm";beta=root/"beta/provider.cppm";main=root/"app/main.cpp"
    ah=root/"alpha/helper.cpp";eh=root/"alpha/extra_helper.cpp";am=root/"alpha/cx.toml";appm=root/"app/cx.toml"
    appm.write_text(appm.read_text().replace('beta = "workspace"\n','',1))
    am.write_text(am.read_text().replace('exports = ["sample_alpha"]','exports = ["sample_alpha", "sample_extra"]',1)
        .replace('sources = ["alpha/provider.cppm"]','sources = ["alpha/provider.cppm", "alpha/extra.cppm", "alpha/helper.cpp", "alpha/extra_helper.cpp"]',1)
        .replace('"alpha/provider.cppm" = "PUBLIC"','"alpha/provider.cppm" = "PUBLIC"\n"alpha/extra.cppm" = "PUBLIC"',1)
        +'\n[dependencies]\nbeta = "workspace"\n')
    ah.write_text('extern "C" int alpha_helper(int input) noexcept {if(input==7)return 19;return 17;}\n')
    eh.write_text('extern "C" int extra_helper(int input) noexcept {if(input==8)return 17;return 19;}\n')
    alpha.write_text('export module sample_alpha;\nimport sample_beta;\nextern "C" int alpha_helper(int) noexcept;\nexport extern "C" int alpha_choose(int input) noexcept {if(input==7)return alpha_helper(input);return beta_choose(input);}\n')
    extra.write_text('export module sample_extra;\nimport sample_alpha;\nextern "C" int extra_helper(int) noexcept;\nexport extern "C" int extra_choose(int input) noexcept {if(input==8)return extra_helper(input);return alpha_choose(input);}\n')
    main.write_text('import sample_extra;\nint main(){if(extra_choose(7)!=19)return 1;if(extra_choose(8)!=17)return 2;if(extra_choose(9)!=19)return 3;return 42;}\n')
    def invoke(name,command,expected,scans,groups,links,runs,reason=""):
        trace=out/(name+".trace");start=time.monotonic_ns()
        proc=subprocess.run([a.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),
            str(cx),"--json",command,"-p","app","--offline"],cwd=root,env=env,capture_output=True,text=True,timeout=120)
        elapsed=time.monotonic_ns()-start
        (out/(name+".stdout")).write_text(proc.stdout);(out/(name+".stderr")).write_text(proc.stderr)
        assert proc.returncode==expected,(name,proc)
        if reason:assert reason in proc.stderr,(name,proc.stderr)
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
        assert graph["bodySafety"]=="proved-closed-source" and graph["supportUnits"]==2
        assert graph["providerPackages"]==2 and graph["multiPrimaryProviderPackages"]==1
        assert set(graph["packageProviders"]["alpha"])=={"sample_alpha","sample_extra"} and graph["packageProviders"]["beta"]==["sample_beta"]
        assert graph["compileOrder"]==own["sources"]==list(map(str,[ah,eh,beta,alpha,extra,main]))
        assert graph["plannedUnits"]==graph["scannedUnits"]==6 and graph["providers"]==graph["dependencyEdges"]==3
        assert group["groupScope"]=="native-strict-module-source-groups-v1" and group["supportUnits"]==2 and group["providerUnits"]==3
        assert group["supportBindings"]==group["supportCalls"]==2 and group["providerImportEdges"]==group["providerImportedCalls"]==2
        assert group["importedCalls"]==5 and own["work"]["crossUnitEdges"]==7
        assert group["interfaceRecords"]==group["interfaceReads"]==group["typedBindings"]==group["interfaceReuses"]==3
        units=group["units"]
        assert [u["kind"] for u in units]==["support","support","provider","provider","provider","importer"]
        assert units[3]["package"]==units[4]["package"]=="alpha" and units[4]["imports"]==["sample_alpha"]
        files={k:Path(v) if Path(v).is_absolute() else root/v for k,v in data["outputs"].items()}
        assert files["object"].read_bytes()[:4]==b"\x7fELF" and files["object"].stat().st_size==own["objectBytes"]
        assert json.loads(files["ownership"].read_text())==own
        safe=Path(str(files["object"])+".native-safety.jsonl");proof=[json.loads(x) for x in safe.read_text().splitlines()][-1]
        assert proof["accepted"] and all(proof[k] for k in ("validatedLowIR","validatedMachine","validatedABI","validatedObject"))
        link=next(iter(data.get("build",data)["linkDetails"].values()))["nativeLink"]
        accepted_link_facts(link,files["app"].read_bytes(),1,0);sdk_link_proof(link,cxc.parent.parent,0)
        return {p:p.read_bytes() for p in [*files.values(),safe]}
    data=invoke("build","build",0,6,1,1,0);verify(data)
    data=invoke("run","run",42,6,1,1,1);saved=verify(data);parent=next(iter(saved)).parent.parent;prior=set(parent.iterdir())
    original={p:p.read_text() for p in (alpha,extra,main,eh)}
    for name,file,new,groups,reason in (
        ("wrong-primary",extra,original[extra].replace("export module sample_extra;","export module sample_unlisted;",1),0,"has no observed provider"),
        ("unused-primary",main,original[main].replace("import sample_extra;","import sample_alpha;",1).replace("extra_choose","alpha_choose"),0,"unused provider outside the application import closure"),
        ("undeclared-package",main,"import sample_beta;\n"+original[main],0,"without a public direct dependency"),
        ("missing-declared-package",alpha,original[alpha].replace("import sample_beta;\n","",1),0,"observe exactly its selected direct provider set"),
        ("intra-package-cycle",alpha,original[alpha].replace("import sample_beta;","import sample_beta;\nimport sample_extra;",1),0,"cycle in actual selected module dependency graph"),
        ("module-visibility",extra,original[extra].replace("return alpha_choose(input);","return beta_choose(input);",1),1,"undeclared function name"),
        ("unsafe-helper",eh,original[eh].replace("if(input==8)return 17;return 19;","int value;return value;",1),1,"CXN1003"),
    ):
        file.write_text(new);data=invoke(name,"run",1,6,groups,0,0,reason)
        assert not data.get("outputs") and set(parent.iterdir())==prior and all(p.read_bytes()==v for p,v in saved.items()),name
        file.write_text(original[file])
    data=invoke("restored","run",42,6,1,1,1);verify(data)
(out/"observations.json").write_text(json.dumps(results,indent=2))
print("S40_NATIVE_STRICT_MULTI_PRIMARY_CONSUMER_PASS cases="+str(len(results)))
