#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CP163 selected FS-paths-v2 evidence contract, same CP121 own runtime."""
import argparse,ast,itertools,json,os,re,struct,subprocess,time
from pathlib import Path

def load(path):return json.loads(path.read_text())
def physical(path):
    st=Path(path).stat()
    return st.st_dev,st.st_ino,st.st_size
def recorded(row):return row["device"],row["inode"],row["bytes"]
def local_literal(path,name):
    raw=path.read_bytes();h=struct.unpack_from("<16sHHIQQQIHHHHHH",raw);assert raw[:6]==b"\x7fELF\x02\x01" and h[11]==64
    sec=[struct.unpack_from("<IIQQQQIIQQ",raw,h[6]+64*i) for i in range(h[12])]
    def data(i):return raw[sec[i][4]:sec[i][4]+sec[i][5]]
    def z(s,i):return s[i:s.index(b"\0",i)].decode()
    names=[z(data(h[13]),x[0]) for x in sec];si=next(i for i,x in enumerate(sec) if x[1]==2)
    syms=[struct.unpack_from("<IBBHQQ",data(si),i) for i in range(0,sec[si][5],24)]
    hits=[x for x in syms if z(data(sec[si][6]),x[0])==name];assert len(hits)==1
    n,info,other,idx,value,size=hits[0];row=sec[idx]
    assert info==1 and row[1]==1 and row[2]==2 and names[idx]==".rodata" and size>0 and value+size<=row[5]
    for entry in sec:
        if entry[1]!=4 or entry[7]!=idx:continue
        assert entry[6]==si
        assert not any(value<=struct.unpack_from("<QQq",raw,entry[4]+i)[0]<value+size for i in range(0,entry[5],24))
    return {"name":name,"binding":0,"type":1,"section":names[idx],"flags":row[2],
            "sectionBytes":row[5],"offset":value,"size":size,"hex":data(idx)[value:value+size].hex()}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage-root",type=Path,required=True);p.add_argument("--receipts",type=Path,required=True)
    a=p.parse_args();s=a.stage_root.resolve(strict=True);out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    cx=s/"source";old=s/"work/cp162-native-cx-strict-base10-contract/receipts"
    old_actions=load(old/"observations-resume.json")
    assert [(x["label"],x["rc"]) for x in old_actions]==[("evidence-compile",0),("focus-link",0),("fixture-compile",0),("fixture-link",0),("fixture-target",42)]
    compile_argv=next(x["argv"] for x in old_actions if x["label"]=="evidence-compile")
    link_argv=next(x["argv"] for x in old_actions if x["label"]=="focus-link")
    assert link_argv[8]=="--link-facts" and link_argv[7]=="--linker=cxclinker"
    sdk=Path(compile_argv[0]).parent.parent;assert sdk.name=="installed-g1-cp121-strict-provider-machine-runtime"
    external=s/"installed-g1-cp163-selected-pinned-regular-read-runtime"
    install=s/"work/cp163-selected-pinned-regular-read-maintenance-native/receipts"
    nested=load(install/"install.stdout")["discovery"];projected=load(install/"selected-v2-discovery-projection.json")
    assert nested==projected and nested["accepted"] and nested["root"]==str(external)
    assert len(nested["selectedComponents"])==16 and nested["work"]["headerFiles"]==10
    fs=nested["components"]["freestanding-fs-paths"];work=nested["work"]
    assert fs["available"] and fs["scope"]=="native-counted-fs-paths-v2"
    assert fs["headerFiles"]==work["fsPathsHeaderFiles"]==7 and fs["headerExtentBytes"]==33897
    assert fs["archiveBytes"]==work["fsPathsArchiveBytes"]==18408 and fs["archiveMembers"]==work["fsPathsArchiveMembers"]==3
    assert (external/"bin/cxc").stat().st_size==37776984
    raw=out/"actual-v2-discovery-compact.json";raw.write_text(json.dumps(nested,separators=(",",":"),ensure_ascii=False))
    assert load(raw)==nested and raw.stat().st_size==15105
    assert all(raw.read_text().count(x)==1 for x in ('"headerFiles":10,"headerBytes":','"scope":"native-counted-fs-paths-v2"','"archiveBytes":18408,"archiveMembers":3','"fsPathsArchiveMembers":3','"driverBytes":64'))
    contract=cx/"src/native_runtime_component_contract.hpp"
    pre=s/"work/cp163-lane3-fs-paths-v2-contract-draft/before/src/native_runtime_component_contract.hpp"
    old_row=b'{"freestanding-fs-paths","native-freestanding-fs-paths-runtime","native-counted-fs-paths-v1","fsPaths","libcxrt-fs-paths.a","FsPaths",2}'
    new_row=b'{"freestanding-fs-paths","native-freestanding-fs-paths-runtime","native-counted-fs-paths-v2","fsPaths","libcxrt-fs-paths.a","FsPaths",3}'
    assert pre.read_bytes().count(old_row)==1 and contract.read_bytes()==pre.read_bytes().replace(old_row,new_row)
    retained=[];dep_sets={};affected=[]
    for obj in [Path(x) for x in link_argv if x.endswith(".obj")]:
        d=load(obj.with_suffix(".dependencies.json"))
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert all(recorded(i)==physical(i["path"]) for i in d["inputs"])
        assert all("/installed-" not in i["path"] or str(sdk) in i["path"] for i in d["inputs"])
        if any(i["path"]==str(contract) for i in d["inputs"]):affected.append(obj)
        else:
            retained.append({"object":str(obj),"bytes":obj.stat().st_size,"identities":len(d["inputs"])})
            dep_sets[obj.name]=d
    assert affected==[old/"evidence.obj"] and len(retained)==7
    (out/"retained-tus.json").write_text(json.dumps({"affected":[str(x) for x in affected],"retained":retained},indent=2))
    env={k:v for k,v in os.environ.items() if not k.startswith("CX_") and k not in ("GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","LD_LIBRARY_PATH")}
    env.update(HOME=str(out),LC_ALL="C",NO_COLOR="1")
    actions=[]
    def run(label,argv,expected,target=False):
        trace=out/(label+".trace");events="execve,execveat,connect,exit,exit_group"+(",open,openat,close,mmap,munmap,brk" if target else "")
        cmd=["/usr/bin/strace","--kill-on-exit","-f","-q","-s","8192","-e","trace="+events,"-o",str(trace),*map(str,argv)]
        start=time.monotonic_ns();q=subprocess.run(cmd,cwd=cx,env=env,capture_output=True,timeout=120)
        elapsed=time.monotonic_ns()-start
        (out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        row={"label":label,"argv":list(map(str,argv)),"traceArgv":cmd,"rc":q.returncode,"elapsedNs":elapsed}
        actions.append(row);(out/"observations.json").write_text(json.dumps(actions,indent=2));print(label,q.returncode,elapsed,flush=True)
        t=trace.read_text();assert len(re.findall(r"execve\(",t))==1 and "execveat(" not in t and "connect(" not in t
        assert q.returncode==expected,(label,q.stderr);return t
    def comp(label,source):
        argv=compile_argv.copy();assert argv[-4]=="-c"
        argv[-6]="--diagnostic-facts="+str(out/(label+".diagnostics.json"))
        argv[-5]="--dependency-facts="+str(out/(label+".dependencies.json"))
        argv[-3]=str(source);argv[-1]=str(out/(label+".obj"))
        run(label+"-compile",argv,0)
        obj=out/(label+".obj");d=load(out/(label+".dependencies.json"));g=load(out/(label+".diagnostics.json"))
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and g["accepted"] and not g["diagnosticCount"]
        assert obj.read_bytes()[:6]==b"\x7fELF\x02\x01" and all(recorded(i)==physical(i["path"]) for i in d["inputs"])
        return obj,d
    source=cx/"src/formal_evidence.cpp";fixture=cx/"tests/formal_evidence_contract.cpp"
    assert source.stat().st_size==34814 and fixture.stat().st_size==4214
    obj,new=comp("evidence",source)
    assert any(i["path"]==str(contract) for i in new["inputs"])
    seen={};common=0
    for d in [*dep_sets.values(),new]:
        for i in d["inputs"]:
            key=i["path"];v=recorded(i)
            if key in seen:assert seen[key]==v;common+=1
            else:seen[key]=v
    argv=[str(obj) if x==str(old/"evidence.obj") else str(out/"focus-link.json") if x==str(old/"focus-link.json") else str(out/"cx") if x==str(old/"cx") else x for x in link_argv]
    assert sum(a!=b for a,b in zip(argv,link_argv))==3
    run("focus-link",argv,0)
    proof=load(out/"focus-link.json")["proof"];assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["sdkRoot"]==str(sdk) and proof["executableBytes"]==(out/"cx").stat().st_size
    (out/"focus-observation.json").write_text(json.dumps({"affected":["evidence"],"retained":retained,"inputIdentityComparisons":common,"runtimeSdk":str(sdk),"externalSelectedSdk":str(external),"focusBytes":proof["executableBytes"]},indent=2))
    fix,d=comp("fixture",fixture)
    for i in d["inputs"]:
        if i["path"] in seen:assert seen[i["path"]]==recorded(i)
    providers=[Path(x["object"]) for x in retained if Path(x["object"]).name in ("historical.obj","reader.obj")]
    assert [x.name for x in providers]==["historical.obj","reader.obj"]
    objs=[fix,obj,*providers]
    # Reuse exact existing physical comparator, without importing its CLI or executing its gates.
    comparator=s/"cxc-source/dev/tests/native_s40_posttoken_writer_api_cli.py"
    node=next(n for n in ast.parse(comparator.read_text()).body if isinstance(n,ast.FunctionDef) and n.name=="weak_bodies")
    scope={"struct":struct};exec(compile(ast.Module(body=[node],type_ignores=[]),str(comparator),"exec"),scope)
    weak={p.name:scope["weak_bodies"](p) for p in objs}
    # Only actual previous role pairs; a new name alone is never accepted.
    expected={
      ("fixture.obj","evidence.obj","_ZN2cx6formal11DiagnosticsC1Ev",18,-4):b"[]\0",
      ("fixture.obj","evidence.obj","_ZN2cx6formal11DiagnosticsC2Ev",18,-4):b"[]\0",
      ("evidence.obj","historical.obj","_ZN2cx6formal5quoteERSsSt17basic_string_viewIcSt11char_traitsIcEE",25,-4):b"0123456789abcdef\0",
      ("evidence.obj","historical.obj","_ZN2cx6formal5quoteERSsSt17basic_string_viewIcSt11char_traitsIcEE",37,12):b"0123456789abcdef\0",
      ("evidence.obj","historical.obj","_ZN2cx6formal5quoteERSsSt17basic_string_viewIcSt11char_traitsIcEE",180,-4):b"\\u00\0",
      ("evidence.obj","historical.obj","_ZNKSt6vectorISsSaISsEE12check_appendEm",62,-4):b"selected vector capacity exceeds max_size\0",
      ("evidence.obj","historical.obj","_ZNKSt6vectorISsSaISsEE12check_lengthEm",38,-4):b"selected vector capacity exceeds max_size\0",
      ("evidence.obj","reader.obj","_ZNKSt6vectorIjSaIjEE12check_lengthEm",38,-4):b"selected vector capacity exceeds max_size\0"}
    rows=[];exact=0;shared=0
    for left,right in itertools.combinations(objs,2):
        common_names=set(weak[left.name])&set(weak[right.name]);shared+=len(common_names)
        for name in sorted(common_names):
            a,b=weak[left.name][name],weak[right.name][name]
            if a==b:exact+=1;continue
            assert a[:2]==b[:2] and len(a[2])==len(b[2]),(left,right,name,"nonmatching physical body")
            for x,y in zip(a[2],b[2]):
                if x==y:continue
                key=(left.name,right.name,name,x[0],x[3])
                assert x[0]==y[0] and x[1]==y[1]==2 and x[3]==y[3] and key in expected,(key,x,y)
                l=local_literal(left,x[2]);r=local_literal(right,y[2]);payload=expected.pop(key)
                assert l["hex"]==r["hex"]==payload.hex() and 0<=x[3]+4<len(payload),(key,l,r)
                rows.append({"role":key,"targetA":l,"targetB":r})
    (out/"actual-weak-preflight.json").write_text(json.dumps({"shared":shared,"exact":exact,"aliases":rows,"remainingPriorRolesNotNeeded":list(expected)},indent=2))
    # All actual strong project imports must resolve across these actual retained/new objects.
    defs=set();imports=set()
    for p in objs:
        q=subprocess.run(["/usr/bin/nm","-g",str(p)],capture_output=True,text=True,check=True)
        (out/(p.name+".symbols.txt")).write_text(q.stdout)
        for line in q.stdout.splitlines():
            z=line.split()
            if len(z)<2:continue
            if z[-2] in ("T","D","B","R","W","V","C"):defs.add(z[-1])
            if z[-2]=="U" and z[-1].startswith(("_ZN2cx","_ZNK2cx")):imports.add(z[-1])
    assert imports<=defs,sorted(imports-defs)
    run("fixture-link",link_argv[:9]+[str(out/"fixture-link.json"),*map(str,objs),"-o",str(out/"fixture")],0)
    proof=load(out/"fixture-link.json")["proof"];assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["sdkRoot"]==str(sdk) and proof["executableBytes"]==(out/"fixture").stat().st_size
    safe=s/"work/cp119-native-cx-strict-v2-integration/receipts/check-safe-task/safety.jsonl"
    pending=s/"work/cp119-native-cx-strict-v2-integration/receipts/check-pending-task/safety.jsonl"
    t=run("fixture-target",[out/"fixture",safe,pending,raw,external,external/"bin/cxc",nested["version"],str((external/"bin/cxc").stat().st_size)],42,True)
    live={};pairs=0;total=0
    for line in t.splitlines():
        m=re.search(r"\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)$",line)
        if m:
            n=int(m[1]);k=int(m[2],16);assert k not in live;live[k]=n
        u=re.search(r"\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0$",line)
        if u:
            k=int(u[1],16);n=int(u[2]);assert live.pop(k,None)==n;total+=n;pairs+=1
    assert not live and pairs
    (out/"target-observation.json").write_text(json.dumps({"rc":42,"mapsReleased":pairs,"bytesReleased":total,"unreleased":live,"actualRawInputBytes":{str(p):p.stat().st_size for p in (safe,pending,raw)},"sourceBytes":fixture.stat().st_size,"objectBytes":fix.stat().st_size,"targetBytes":proof["executableBytes"],"selectedFsPathsScope":fs["scope"],"selectedFsPathsMembers":3,"v1ScopeAndOld2AndWorkMismatchRefused":True,"baseOld8AndUnknown11Refused":True,"sameDataProjectionOnly":True,"fullNativeProductAdmission":False},indent=2))
    print("S40_NATIVE_SELECTED_FS_PATHS_V2_CONTRACT_ACTUAL_PASS",flush=True)
if __name__=="__main__":main()
