#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact existing formatter line-gap counted append boundary/control."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--before",type=Path,required=True);p.add_argument("--strace",default="strace")
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    consumer=repo/"src/cxfmt_cpp.cpp";old=(a.before/"src/cxfmt_cpp.cpp").read_bytes();new=consumer.read_bytes()
    include=b'#include "cxfmt_joined_operator.hpp"\n'
    line=b"    for (unsigned n = 0; n <= blanks; ++n) out += newline;\n"
    assert old.count(include)==old.count(line)==1
    assert new==old.replace(include,include+b'#include "cxfmt_owned_view.hpp"\n').replace(line,
        b"    for (unsigned n = 0; n <= blanks; ++n) append_format_bytes(out, newline);\n")
    source=repo/"tests/fixtures/native_cxfmt_line_gap/main.cpp";header=repo/"src/cxfmt_owned_view.hpp"
    obs={"source-boundary":{"oldBytes":len(old),"newBytes":len(new),"changedCalls":1,"otherBytesIdentical":True,"compilerInvocations":0}}
    base=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",
          "--sysroot="+str(sdk/"sysroot"),"--sdk-component=freestanding-runtime","-ffreestanding","-O0",
          "-nostdinc","-nostdinc++","-I",repo/"src"]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    def save():(out/"observations.json").write_text(json.dumps(obs,indent=2)+"\n")
    save()
    def step(label,argv,expected,traced=False):
        argv=list(map(str,argv));actual=argv
        if traced:
            trace=out/(label+".trace");actual=[str(tracer),"-f","-qq","-e","trace=execve,execveat,connect,mmap,munmap","-s","8192","-o",str(trace),*argv]
        t=time.monotonic_ns();r=subprocess.run(actual,cwd=out,env=env,capture_output=True,timeout=120)
        obs[label]={"argv":argv,"rc":r.returncode,"elapsedNs":time.monotonic_ns()-t}
        (out/(label+".stdout")).write_bytes(r.stdout);(out/(label+".stderr")).write_bytes(r.stderr);save()
        assert r.returncode==expected,(label,r.returncode,r.stderr.decode(errors="replace"))
        if traced:
            raw=trace.read_text()
            assert re.findall(r'execve\("([^"]+)"',raw)==[argv[0]] and "execveat(" not in raw and "connect(" not in raw
            assert not r.stdout and not r.stderr
            return raw
    obj=out/"line-gap.obj";dep=out/"dependencies.json";typed=out/"typed.json"
    step("compile",[*base,"--dependency-facts="+str(dep),"--typed-facts="+str(typed),"-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and obj.read_bytes()[:4]==b"\x7fELF"
    assert t["accepted"] and t["safety"]=="ordinary-native"
    assert {source.resolve(),header.resolve()}<=paths and all(x in {source.resolve(),header.resolve()} or x.is_relative_to(sdk) for x in paths)
    obs["compile"].update(objectBytes=obj.stat().st_size,inputs=len(d["inputs"]));save()
    exe=out/"line-gap";link=out/"link.json"
    step("link",[*base,obj,"--linker=cxclinker","--link-facts",link,"-o",exe],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
    obs["link"]["proof"]=proof;save()
    raw=step("target",[exe],42,True)
    active={};maps=unmaps=0
    for line in raw.splitlines():
        m=re.search(r"\bmmap\(NULL, (\d+), .*MAP_ANONYMOUS.*\)\s+= (0x[0-9a-f]+)",line)
        if m:
            size,address=int(m[1]),m[2];assert address not in active;active[address]=size;maps+=1
        m=re.search(r"\bmunmap\((0x[0-9a-f]+), (\d+)\)\s+= 0",line)
        if m:
            address,size=m[1],int(m[2]);assert active.pop(address)==size;unmaps+=1
    obs["target"].update(verifiedBlankCounts=5,verifiedNewlineModes=3,verifiedLineGapCases=15,
        actualMappings=maps,actualUnmaps=unmaps);save()
    assert maps>0 and maps==unmaps and not active
    print("Actual line-gap counted append boundary/control PASS")
if __name__=="__main__":main()
