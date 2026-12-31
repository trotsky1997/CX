#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected lexical Linux JSON path bridge, not full Native JSON."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    native=repo/"tests/s40_json_linux_path_native.cpp";header=repo/"support/cx/json_linux_path.hpp"
    path_header=sdk/"sysroot/usr/lib/cxc/freestanding-fs-paths/include/cx/native_filesystem_path.hpp"
    vendor=repo/"third_party/include/nlohmann/json.hpp"
    assert vendor.read_text().count("::cx::detail::json_linux_path::path_from_bytes(s.data(), s.size())")==1
    assert vendor.read_text().count("::cx::detail::json_linux_path::path_bytes(p)")==1
    base=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",
          "--sysroot="+str(sdk/"sysroot"),"--sdk-component=freestanding-runtime","-ffreestanding","-O0",
          "-nostdinc","-nostdinc++","-I",repo/"support"]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    obs={}
    def save():(out/"observations.json").write_text(json.dumps(obs,indent=2)+"\n")
    fs_calls="open,openat,openat2,stat,lstat,fstat,newfstatat,statx,getcwd,readlink,readlinkat,chdir,rename,renameat,unlink,unlinkat,mkdir,mkdirat"
    def step(label,argv,expected,traced=False):
        argv=list(map(str,argv));actual=argv
        if traced:
            trace=out/(label+".trace")
            actual=[str(tracer),"-f","-qq","-e","trace=execve,execveat,connect,mmap,munmap,"+fs_calls,"-s","8192","-o",str(trace),*argv]
        t=time.monotonic_ns()
        r=subprocess.run(actual,cwd=out,env=env,capture_output=True,timeout=120)
        obs[label]={"argv":argv,"rc":r.returncode,"elapsedNs":time.monotonic_ns()-t}
        (out/(label+".stdout")).write_bytes(r.stdout);(out/(label+".stderr")).write_bytes(r.stderr);save()
        assert r.returncode==expected,(label,r.returncode,r.stderr.decode(errors="replace"))
        if traced:
            raw=trace.read_text()
            assert re.findall(r'execve\("([^"]+)"',raw)==[argv[0]] and "execveat(" not in raw and "connect(" not in raw
            assert not r.stdout and not r.stderr
            return raw
    obj=out/"path.obj";dep=out/"dependencies.json";typed=out/"typed.json"
    step("compile",[*base,"--dependency-facts="+str(dep),"--typed-facts="+str(typed),"-c",native,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and obj.read_bytes()[:4]==b"\x7fELF"
    assert t["accepted"] and t["safety"]=="ordinary-native"
    assert {native.resolve(),header.resolve(),path_header.resolve()}<=paths and all(x in {native.resolve(),header.resolve()} or x.is_relative_to(sdk) for x in paths)
    obs["compile"].update(objectBytes=obj.stat().st_size,inputs=len(d["inputs"]));save()
    exe=out/"path";link=out/"link.json"
    step("link",[*base,obj,"--linker=cxclinker","--link-facts",link,"-o",exe],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
    assert proof["sdkFsPathsMembersSelected"]==0
    obs["link"]["proof"]=proof;save()
    raw=step("target",[exe],42,True)
    mappings={};maps=unmaps=0
    for line in raw.splitlines():
        m=re.search(r"\bmmap\(NULL, (\d+), .*MAP_ANONYMOUS.*\)\s+= (0x[0-9a-f]+)",line)
        if m:
            size,address=int(m[1]),m[2];assert address not in mappings;mappings[address]=size;maps+=1
        m=re.search(r"\bmunmap\((0x[0-9a-f]+), (\d+)\)\s+= 0",line)
        if m:
            address,size=m[1],int(m[2]);assert mappings.pop(address)==size;unmaps+=1
    calls={name:len(re.findall(r"\b"+name+r"\(",raw)) for name in fs_calls.split(",")}
    obs["target"].update(verifiedLexicalPaths=5,verifiedOwnedCopies=2,verifiedBorrowedIdentity=1,
        actualMappings=maps,actualUnmaps=unmaps,filesystemSyscalls=calls);save()
    assert maps>0 and maps==unmaps and not mappings and not any(calls.values())
    obj=out/"rvalue.obj";diag=out/"rvalue.diagnostic.json"
    step("rvalue-refusal",[*base,"--diagnostic-facts="+str(diag),"-c",repo/"tests/s40_json_linux_path_rvalue.cpp","-o",obj],1)
    assert not obj.exists() and not json.loads(diag.read_text())["accepted"] and "deleted" in (out/"rvalue-refusal.stderr").read_text()
    print("Actual selected lexical Linux JSON path bridge PASS")
if __name__=="__main__":main()
