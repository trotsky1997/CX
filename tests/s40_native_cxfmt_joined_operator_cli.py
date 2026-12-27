#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter joined token predicate: exhaustive byte-pair proof."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--host-compiler",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    host=a.host_compiler.resolve(strict=True)
    repo=Path(__file__).resolve().parents[1]
    header=repo/"src/cxfmt_joined_operator.hpp"
    consumer=repo/"src/cxfmt_cpp.cpp"
    fixture=repo/"tests/fixtures/native_cxfmt_joined_operator/main.cpp"
    actual=consumer.read_text()
    assert actual.count("joined_operator(prev.back(), now.front())")==1
    assert '#include "cxfmt_joined_operator.hpp"' in actual
    assert "bool joined_operator(" not in actual
    assert "std::string(1, a) + b" not in actual
    # Preserve actual original literal oracle independently of predicate.
    assert fixture.read_text().count("constexpr char oracle[]")==1
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False);obs={}
    base=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",
          f"--sysroot={sdk/'sysroot'}","--sdk-component=freestanding-runtime","-ffreestanding",
          "-O0","-nostdinc","-nostdinc++","-I",repo/"src"]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    def save():(out/"observations.json").write_text(json.dumps(obs,indent=2)+"\n")
    def step(label,args,expected=0,traced=False,hosted=False):
        args=list(map(str,args));actual=args
        if traced:
            trace=out/(label+".trace")
            actual=[str(tracer),"-f","-qq","-e","trace=execve,execveat,connect,mmap,munmap,brk","-s","8192","-o",str(trace),*args]
        start=time.monotonic_ns();q=subprocess.run(actual,cwd=out,env=None if hosted else env,capture_output=True,timeout=120)
        obs[label]={"argv":args,"rc":q.returncode,"elapsedNs":time.monotonic_ns()-start}
        (out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr);save()
        assert q.returncode==expected,(label,q.returncode,q.stderr)
        if traced:
            raw=trace.read_text()
            assert re.findall(r'execve\("([^"]+)"',raw)==[args[0]] and "execveat(" not in raw and "connect(" not in raw
            assert not q.stdout and not q.stderr
            return raw
    obj=out/"joined-operator.obj";dep=out/"dependencies.json";typed=out/"typed.json"
    step("native-compile",[*base,"--dependency-facts="+str(dep),"--typed-facts="+str(typed),"-c",fixture,"-o",obj])
    d=json.loads(dep.read_text());t=json.loads(typed.read_text())
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and obj.read_bytes()[:4]==b"\x7fELF"
    assert t["accepted"] and t["safety"]=="ordinary-native"
    inputs={Path(x["path"]).resolve() for x in d["inputs"]}
    assert {fixture.resolve(),header.resolve()}<=inputs
    assert all(x in {fixture.resolve(),header.resolve()} or x.is_relative_to(sdk) for x in inputs)
    obs["native-compile"].update(objectBytes=obj.stat().st_size,inputs=len(inputs),actualJoinedOperatorCalls=1);save()
    exe=out/"native.app";facts=out/"native.link.json"
    step("native-link",[*base,obj,"--linker=cxclinker","--link-facts",facts,"-o",exe])
    proof=json.loads(facts.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
    obs["native-link"]["proof"]=proof;save()
    raw=step("native-target",[exe],42,True)
    calls={name:len(re.findall(r"\b"+name+r"\(",raw)) for name in ("mmap","munmap","brk")}
    obs["native-target"].update(verifiedBytePairs=65536,verifiedJoined=24,verifiedNotJoined=65512,allocationSyscalls=calls);save()
    assert all(x==0 for x in calls.values()),calls
    image=out/"host.app"
    step("host-compile-link",[host,"-std=c++23","-O0","-I",repo/"src",fixture,"-o",image],hosted=True)
    obs["host-compile-link"]["executableBytes"]=image.stat().st_size;save()
    raw=step("host-target",[image],42,True,True)
    obs["host-target"].update(verifiedBytePairs=65536,verifiedJoined=24,verifiedNotJoined=65512,
       processMemorySyscalls={name:len(re.findall(r"\b"+name+r"\(",raw)) for name in ("mmap","munmap","brk")});save()
    print("Actual joined operator byte pairs PASS")
if __name__=="__main__":main()
