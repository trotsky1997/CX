#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual counted TOML lexical scanner with retained real cursor provider."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","sdk-discovery","directory","cursor-receipt"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    meta=json.loads(a.sdk_discovery.read_text())
    assert meta["schema"]=="cxc.native-sdk-discovery.v1" and meta["accepted"]
    assert meta["backend"]=="native" and meta["frontend"]=="CXCfronted"
    assert meta["profile"]=="native-freestanding-runtime" and meta["target"]=="linux-x64"
    assert meta["driver"]==str(driver) and meta["root"]==str(sdk) and meta["sysroot"]==str(sdk/"sysroot")
    cursor_header=root/"src/native_toml_source.hpp";cursor_source=root/"src/native_toml_source.cpp"
    header=root/"src/native_toml_lexer.hpp";provider=root/"src/native_toml_lexer.cpp"
    fixture=root/"tests/native_toml_lexer.cpp"
    assert [x.stat().st_size for x in (header,provider,fixture,cursor_header,cursor_source)]==[1801,10519,8548,1207,2848]
    retained=a.cursor_receipt.resolve(strict=True);prior=json.loads(retained.read_text())
    assert prior["scope"]=="native-toml-source-cursor" and prior["controlGroups"]==6 and prior["singleBytes"]==256
    assert [x["rc"] for x in prior["events"]]==[0,0,0,42]
    before=prior["events"][0]["argv"];assert before[0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in before
    obj0=Path(before[-1]).resolve(strict=True);assert obj0==retained.parent/"provider.obj"
    assert obj0.stat().st_size==prior["physical"]["provider"]["objectBytes"]==4128
    dep0=json.loads((retained.parent/"provider.dependencies.json").read_text())
    assert dep0["accepted"] and dep0["complete"] and dep0["objectBytes"]==obj0.stat().st_size
    for x in dep0["inputs"]:
        path=Path(x["path"]).resolve(strict=True);st=path.stat()
        assert (st.st_dev,st.st_ino,st.st_size)==(x["device"],x["inode"],x["bytes"]),path
        assert st.st_mtime_ns<=obj0.stat().st_mtime_ns,path
        assert path in {cursor_header,cursor_source} or path.is_relative_to(sdk/"sysroot")
    assert prior["physical"]["provider"]["imports"]==[]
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
    objects=[obj0];rows={"retainedCursor":prior["physical"]["provider"]}
    for label,src in (("provider",provider),("fixture",fixture)):
        obj=out/(label+".obj");dep=out/(label+".dependencies.json");typed=out/(label+".typed.json")
        diag=out/(label+".diagnostic.json")
        run(label,[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}",
                   "-c",src,"-o",obj],0)
        d=json.loads(dep.read_text());t=json.loads(typed.read_text());g=json.loads(diag.read_text())
        paths={Path(x["path"]).resolve() for x in d["inputs"]}
        assert g["accepted"] and g["complete"] and not g["diagnosticCount"]
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert {src,header,cursor_header}<=paths and all(x in {src,header,cursor_header} or x.is_relative_to(sdk/"sysroot") for x in paths)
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
    direct={x for x in rows["fixture"]["imports"] if "Lexer" in x and "toml_native" in x}
    assert any("4next" in x for x in direct) and direct<=set(rows["provider"]["strongFunctions"]),direct
    cursor_edges={x for label in ("fixture","provider") for x in rows[label]["imports"] if "SourceCursor" in x and "toml_native" in x}
    assert cursor_edges<=set(rows["retainedCursor"]["strongFunctions"]),cursor_edges
    assert any("SourceCursorC" in x for x in cursor_edges) and any("4peek" in x for x in cursor_edges) and any("7consume" in x for x in cursor_edges),cursor_edges
    app=out/"lexer.app";link=out/"link.json"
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
    result={"scope":"native-toml-lexer","events":events,"physical":rows,"directProviderEdges":sorted(direct),
            "retainedCursorEdges":sorted(cursor_edges),"retainedCursorReceipt":str(retained),
            "link":proof,"controlGroups":7,"maps":maps,"releases":releases,"mappedBytes":mapped,
            "outstandingMaps":len(live),"fullGrammar":False,"consumerMigrated":False,"strict":False}
    (out/"observation.json").write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result))
if __name__=="__main__":main()
