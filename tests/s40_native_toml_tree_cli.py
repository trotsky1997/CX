#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual indexed TOML tree/path transitions direct ordinary Native gate."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","sdk-discovery","directory"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    meta=json.loads(a.sdk_discovery.read_text())
    assert meta["schema"]=="cxc.native-sdk-discovery.v1" and meta["accepted"]
    assert meta["backend"]=="native" and meta["frontend"]=="CXCfronted"
    assert meta["profile"]=="native-freestanding-runtime" and meta["target"]=="linux-x64"
    assert meta["driver"]==str(driver) and meta["root"]==str(sdk) and meta["sysroot"]==str(sdk/"sysroot")
    source_header=root/"src/native_toml_source.hpp";scalar_header=root/"src/native_toml_scalar.hpp"
    header=root/"src/native_toml_tree.hpp";provider=root/"src/native_toml_tree.cpp"
    fixture=root/"tests/native_toml_tree.cpp"
    assert [x.stat().st_size for x in (header,provider,fixture,source_header,scalar_header)]==[3490,10537,10033,1207,808]
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",
           f"--sysroot={sdk/'sysroot'}","-O0","-ffreestanding","-nostdinc","-nostdinc++",
           "--sdk-component=freestanding-runtime","-I",root/"src"]
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH",
                "CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    tracer=Path(shutil.which("strace")).resolve(strict=True);events=[]
    def save(obj): (out/"events.json").write_text(json.dumps(obj,indent=2)+"\n")
    def run(label,argv,expected,trace_calls="execve,execveat,connect"):
        t=time.monotonic_ns();trace=out/(label+".trace")
        q=subprocess.run([str(tracer),"-f","-qq","-e","trace="+trace_calls,"-s","8192","-o",str(trace),*map(str,argv)],
                         cwd=root,env=env,capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-t
        (out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        events.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":elapsed,"executed":executed})
        save(events)
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw
        assert q.returncode==expected,(label,q.returncode,q.stderr)
        return raw,q
    objects=[];rows={}
    for label,src in (("provider",provider),("fixture",fixture)):
        obj=out/(label+".obj");dep=out/(label+".dependencies.json");typed=out/(label+".typed.json")
        diag=out/(label+".diagnostic.json")
        run(label,[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}",
                   "-c",src,"-o",obj],0)
        d=json.loads(dep.read_text());t=json.loads(typed.read_text());g=json.loads(diag.read_text())
        paths={Path(x["path"]).resolve() for x in d["inputs"]}
        assert g["accepted"] and g["complete"] and not g["diagnosticCount"]
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert {src,header,source_header,scalar_header}<=paths and all(x in {src,header,source_header,scalar_header} or x.is_relative_to(sdk/"sysroot") for x in paths)
        assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes()[:4]==bytes([127])+b"ELF"
        q=subprocess.run(["readelf","-W","-s","-r",str(obj)],capture_output=True,timeout=30)
        (out/(label+".elf")).write_bytes(q.stdout);(out/(label+".elf.stderr")).write_bytes(q.stderr)
        assert q.returncode==0
        syms=[x.split() for x in q.stdout.decode().splitlines()]
        defs=sorted({x[-1] for x in syms if len(x)>=8 and x[3:5]==["FUNC","GLOBAL"] and x[6]!="UND"})
        und=sorted({x[-1] for x in syms if len(x)>=8 and x[6]=="UND"})
        rows[label]={"objectBytes":obj.stat().st_size,"actualInputs":len(paths),"strongFunctions":defs,"imports":und}
        objects.append(obj)
        (out/"physical.json").write_text(json.dumps(rows,indent=2)+"\n")
    direct={x for x in rows["fixture"]["imports"] if "Tree" in x and "toml_native" in x}
    assert direct<=set(rows["provider"]["strongFunctions"]),direct
    for role in ("3add","7put_key","6header","6lookup","12append_array"):
        assert any(role in x for x in direct),(role,direct)
    app=out/"tree.app";link=out/"link.json"
    run("link",[*flags,*objects,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk")
    assert not q.stdout and not q.stderr and "brk(" not in raw,raw
    live={};maps=0;releases=0;mapped=0
    for line in raw.splitlines():
        if "mmap(" in line:
            m=re.search(r"\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)",line)
            assert m,line
            size,addr=int(m[1]),m[2];assert addr not in live and size>0
            live[addr]=size;maps+=1;mapped+=size
        if "munmap(" in line:
            m=re.search(r"\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0",line)
            assert m and live.pop(m[1])==int(m[2]),line
            releases+=1
    assert maps==releases and not live
    result={"scope":"native-toml-tree-path","events":events,"physical":rows,"directProviderEdges":sorted(direct),
            "link":proof,"controlGroups":7,"growthOrderedKeys":258,"maps":maps,"releases":releases,
            "mappedBytes":mapped,"outstandingMaps":len(live),"fullGrammar":False,"consumerMigrated":False,"strict":False}
    (out/"observation.json").write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result))
if __name__=="__main__":main()
