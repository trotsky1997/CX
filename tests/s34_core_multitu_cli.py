#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual closed-source Strict header group and explicit ordinary Core BMI consumer."""
import argparse,json,subprocess,tempfile,time,shutil
from pathlib import Path
from s34_core_multitu_observe import ownership_observation,module_observation
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
fixture=Path(__file__).resolve().parent/"fixtures/s34-core-multitu"
sdk=cxc.parent.parent/"sysroot"
include_root=sdk/"usr/lib/cxc/core-headers/include"
bmi=sdk/"usr/lib/cxc/modules/cx.core.bmi";module_obj=sdk/"usr/lib/cxc/modules/cx.core.obj"
assert (include_root/"cx/core/strict.hpp").is_file() and bmi.is_file() and module_obj.is_file()
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu",f"--sysroot={sdk}"]
observed={}
with tempfile.TemporaryDirectory(prefix="s34-core-multitu-") as tmp:
    root=Path(tmp).resolve()
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=90)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert (q.returncode!=0 if expected=="reject" else q.returncode==expected),(label,q.returncode,q.stdout,q.stderr)
        return q
    def copy(name):
        p=root/name;p.write_bytes((fixture/name).read_bytes());return p
    def keep(*paths):
        for p in paths:
            if p.is_file():shutil.copyfile(p,out/p.name)
    def link_run(name,edition,objects):
        exe=root/(name+".bin");facts=root/(name+".link.json")
        call(name+"-link",base+[f"-std=c++{edition}","--linker=cxclinker",*objects,"--link-facts",facts,"-o",exe],0)
        row=json.loads(facts.read_text());proof=row["proof"]
        assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
        assert proof["executableBytes"]==exe.stat().st_size
        keep(facts);call(name+"-execute",[exe],42)
        return exe
    def group(label,sources,expect):
        obj=root/(label+".o");safety=root/(label+".safety.jsonl");ownership=root/(label+".ownership.json")
        q=call(label,base+["-std=c++26","--sdk-component=core-headers","--strict-program","--strict","-c",
                  *sources,"-o",obj,"--safety-report="+str(safety),"--ownership-facts="+str(ownership)],expect)
        keep(obj,safety,ownership)
        if expect=="reject":
            assert not obj.exists() and not ownership.exists()
        else:assert obj.is_file() and safety.is_file() and ownership.is_file()
        events=[json.loads(line) for line in safety.read_text().splitlines()]
        return obj,ownership,events,q
    provider=copy("header-provider.cpp");main=copy("header-main.cpp")
    obj,ownership,events,_=group("header-group",[provider,main],0)
    policy=next(row for row in events if row["kind"]=="policy")
    summary=next(row for row in events if row["kind"]=="summary")
    checked=ownership_observation(json.loads(ownership.read_text()),[provider,main],obj,policy,summary)
    exe=link_run("header-group",26,[obj])
    originals={p:p.read_bytes() for p in (obj,ownership,exe)}
    for label,sources,source,code,line in (
            ("header-bounds",[copy("header-unsafe.cpp"),main],"header-unsafe.cpp","CX3001",4),
            ("header-unknown",[provider,copy("header-unknown.cpp")],"header-unknown.cpp","CXN0001",None)):
        _,_,events,q=group(label,sources,"reject")
        assert any(e["kind"]=="diagnostic" and e.get("code")==code and Path(e.get("file","")).name==source
                   and e.get("column",0)>0 and (line is None or e.get("line")==line) for e in events),(label,events,q.stderr)
        assert not next(e for e in events if e["kind"]=="summary")["accepted"]
        assert all(p.read_bytes()==raw for p,raw in originals.items())
    header=copy("module-header.cpp");header_obj=root/"module-header.obj";deps=root/"module-header.dependencies.json"
    call("module-header-compile",base+["-std=c++23","--sdk-component=core-headers","--dependency-facts="+str(deps),
                                      "-c",header,"-o",header_obj],0)
    keep(header_obj,deps)
    consumer=copy("module-main.cpp");consumer_obj=root/"module-main.o";imports=root/"module-main.imports.json"
    call("module-import-compile",base+["-std=c++23","--module-import=cx.core="+str(bmi),
                 "--module-import-facts="+str(imports),"-c",consumer,"-o",consumer_obj],0)
    keep(consumer_obj,imports)
    module=module_observation(json.loads(imports.read_text()),bmi,module_obj,consumer_obj,header_obj,json.loads(deps.read_text()),include_root)
    module_exe=link_run("module-mixed",23,[module_obj,header_obj,consumer_obj])
    old={p:p.read_bytes() for p in (header_obj,consumer_obj,imports,module_exe)}
    for label,src,mapping in (("module-unknown",copy("module-unknown.cpp"),bmi),
                                ("module-missing-bmi",consumer,root/"missing.bmi")):
        reject_obj=root/(label+".o");reject_facts=root/(label+".imports.json")
        q=call(label,base+["-std=c++23","--module-import=cx.core="+str(mapping),
                 "--module-import-facts="+str(reject_facts),"-c",src,"-o",reject_obj],"reject")
        assert not reject_obj.exists()
        if reject_facts.exists():assert not json.loads(reject_facts.read_text()).get("accepted",False)
        if label=="module-unknown":assert "module-unknown.cpp:3:12: undeclared function name" in q.stderr,(q.stdout,q.stderr)
        else:assert "module-main.cpp:1:1: native module BMI is not a regular file" in q.stderr,(q.stdout,q.stderr)
        keep(reject_facts)
        assert all(p.read_bytes()==raw for p,raw in old.items())
(out/"observations.json").write_text(json.dumps({"processes":observed,"group":checked,"module":module},indent=2)+"\n")
print("S34_CORE_MULTITU_CLI_PASS cases="+str(len(observed)))
