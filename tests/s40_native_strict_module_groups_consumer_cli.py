#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Genuine selected provider packages each with an ordinary support source.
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
with tempfile.TemporaryDirectory(prefix="s40-group-consumer-") as tmp:
    root=Path(tmp).resolve();shutil.copytree(fixture,root,dirs_exist_ok=True)
    alpha=root/"alpha/provider.cppm";beta=root/"beta/provider.cppm";main=root/"app/main.cpp"
    ah=root/"alpha/helper.cpp";bh=root/"beta/helper.cpp";unused=root/"alpha/unused.cpp"
    am=root/"alpha/cx.toml";bm=root/"beta/cx.toml";appm=root/"app/cx.toml"
    appm.write_text(appm.read_text().replace('alpha = "workspace"\n','',1))
    am.write_text(am.read_text().replace('sources = ["alpha/provider.cppm"]','sources = ["alpha/provider.cppm", "alpha/helper.cpp"]',1))
    bm.write_text(bm.read_text().replace('sources = ["beta/provider.cppm"]','sources = ["beta/provider.cppm", "beta/helper.cpp"]',1)+'\n[dependencies]\nalpha = "workspace"\n')
    ah.write_text('extern "C" int alpha_helper(int input) noexcept {if(input==7)return 19;return 17;}\n')
    bh.write_text('extern "C" int beta_helper(int input) noexcept {if(input==8)return 17;return 19;}\n')
    alpha.write_text('export module sample_alpha;\nextern "C" int alpha_helper(int) noexcept;\nexport extern "C" int alpha_choose(int input) noexcept {return alpha_helper(input);}\n')
    beta.write_text('export module sample_beta;\nimport sample_alpha;\nextern "C" int beta_helper(int) noexcept;\nexport extern "C" int beta_choose(int input) noexcept {if(input==7)return alpha_choose(input);return beta_helper(input);}\n')
    main.write_text('import sample_beta;\nint main(){if(beta_choose(7)!=19)return 1;if(beta_choose(8)!=17)return 2;return 42;}\n')
    unused.write_text('extern "C" int unused_helper(int input) noexcept {return input;}\n')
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
        data=json.loads(proc.stdout);data=data.get("data",data)
        results.append({"name":name,"rc":proc.returncode,"elapsedNs":elapsed,"scans":scans,"groupCompiles":groups,"links":links,"targetRuns":runs})
        return data
    def verify(data):
        graph=data["nativeModuleGraph"];group=data["nativeStrictModuleProgram"];own=data["nativeOwnership"]
        assert graph["graphValidated"] and graph["accepted"] and graph["bodySafety"]=="proved-closed-source"
        assert data["moduleImportMode"]=="strict-closed-source" and graph["supportUnits"]==2
        assert graph["compileOrder"]==own["sources"]==list(map(str,[ah,bh,alpha,beta,main]))
        assert graph["plannedUnits"]==graph["scannedUnits"]==5 and graph["providers"]==graph["dependencyEdges"]==2
        assert group["groupScope"]=="native-strict-module-source-groups-v1" and group["supportUnits"]==2
        assert group["supportBindings"]==group["supportCalls"]==2 and group["providerUnits"]==2 and group["importerUnits"]==1
        assert group["providerImportEdges"]==group["providerImportedCalls"]==1 and group["importedCalls"]==3
        assert own["work"]["crossUnitEdges"]==5 and group["interfaceRecords"]==group["typedBindings"]==2
        au,bu,ap,bp,iu=group["units"]
        assert au["kind"]==bu["kind"]=="support" and au["package"]=="alpha" and bu["package"]=="beta"
        assert au["supportFunctions"]==bu["supportFunctions"]==1 and ap["supportBindings"]==bp["supportBindings"]==1
        assert ap["supportCalls"]==bp["supportCalls"]==1 and iu["supportCalls"]==0
        files={k:Path(v) if Path(v).is_absolute() else root/v for k,v in data["outputs"].items()}
        assert files["object"].read_bytes()[:4]==b"\x7fELF" and files["object"].stat().st_size==own["objectBytes"]
        assert json.loads(files["ownership"].read_text())==own
        safety=Path(str(files["object"])+".native-safety.jsonl");proof=[json.loads(x) for x in safety.read_text().splitlines()][-1]
        assert proof["accepted"] and all(proof[k] for k in ("validatedLowIR","validatedMachine","validatedABI","validatedObject"))
        link=next(iter(data.get("build",data)["linkDetails"].values()))["nativeLink"]
        accepted_link_facts(link,files["app"].read_bytes(),1,0);sdk_link_proof(link,cxc.parent.parent,0)
        return {p:p.read_bytes() for p in [*files.values(),safety]}
    data=invoke("build","build",0,5,1,1,0);verify(data)
    data=invoke("run","run",42,5,1,1,1);saved=verify(data);parent=next(iter(saved)).parent.parent;prior=set(parent.iterdir())
    original={p:p.read_text() for p in (alpha,beta,main,ah,bh,am)}
    for name,file,new,scans,groups,reason in (
        ("wrong-package",beta,original[beta].replace('extern "C" int beta_helper(int) noexcept;','extern "C" int alpha_helper(int) noexcept;\nextern "C" int beta_helper(int) noexcept;').replace("return alpha_choose(input);","return alpha_helper(input);"),5,1,"no matching prior same-package definition"),
        ("unselected-support",am,original[am].replace(', "alpha/helper.cpp"','',1),4,1,"no matching prior same-package definition"),
        ("private-helper",main,original[main].replace("beta_choose(7)","alpha_helper(7)",1),5,1,"undeclared function name"),
        ("unsafe-support",ah,original[ah].replace("if(input==7)return 19;return 17;","int value;return value;",1),5,1,"CXN1003"),
        ("support-import",bh,"import sample_alpha;\n"+original[bh],5,0,"ordinary non-importing source"),
        ("unused-support",am,original[am].replace('"alpha/helper.cpp"]','"alpha/helper.cpp", "alpha/unused.cpp"]',1),6,1,"used support units disagree"),
    ):
        file.write_text(new);data=invoke(name,"run",1,scans,groups,0,0,reason)
        assert not data.get("outputs") and set(parent.iterdir())==prior and all(p.read_bytes()==v for p,v in saved.items()),name
        file.write_text(original[file])
    data=invoke("restored","run",42,5,1,1,1);verify(data)
(out/"observations.json").write_text(json.dumps(results,indent=2))
print("S40_NATIVE_STRICT_MODULE_GROUPS_CONSUMER_PASS cases="+str(len(results)))
