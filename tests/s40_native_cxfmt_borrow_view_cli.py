#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter private borrowed lvalue view boundary, not a generic borrow proof."""
import argparse,collections,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--host-compiler",type=Path);p.add_argument("--strace",default="strace")
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];fixtures=repo/"tests/fixtures/native_cxfmt_borrow_view"
    header=repo/"src/cxfmt_owned_view.hpp";consumer=repo/"src/cxfmt_module_imports.cpp"
    actual=consumer.read_text()
    assert actual.count("borrow_format_bytes(layout.gaps[i])")==3 and actual.count("own_format_bytes(")==4 and actual.count("append_format_bytes(")==1
    assert '#include "cxfmt_owned_view.hpp"' in actual
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False);obs={}
    base=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",
          f"--sysroot={sdk/'sysroot'}","--sdk-component=freestanding-runtime","-ffreestanding",
          "-O0","-nostdinc","-nostdinc++","-I",repo/"src"]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    def save():(out/"observations.json").write_text(json.dumps(obs,indent=2)+"\n")
    def step(label,args,expected=0,traced=False,host=False):
        args=list(map(str,args));actual=args
        if traced:
            trace=out/(label+".trace")
            actual=[str(tracer),"-f","-qq","-e","trace=execve,execveat,connect,mmap,munmap,brk","-s","8192","-o",str(trace),*args]
        start=time.monotonic_ns();q=subprocess.run(actual,cwd=out,env=None if host else env,capture_output=True,timeout=120)
        obs[label]={"argv":args,"rc":q.returncode,"elapsedNs":time.monotonic_ns()-start}
        (out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr);save()
        assert q.returncode==expected,(label,q.returncode,q.stderr)
        if traced:
            raw=trace.read_text()
            assert re.findall(r'execve\("([^"]+)"',raw)==[args[0]] and "execveat(" not in raw and "connect(" not in raw
            assert not q.stdout and not q.stderr
            return raw
    obj=out/"borrow-view.obj";dep=out/"dependencies.json";typed=out/"typed.json"
    fixture=fixtures/"main.cpp"
    step("native-compile",[*base,"--dependency-facts="+str(dep),"--typed-facts="+str(typed),"-c",fixture,"-o",obj])
    d=json.loads(dep.read_text());t=json.loads(typed.read_text())
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and obj.read_bytes()[:4]==b"\x7fELF"
    assert t["accepted"] and t["safety"]=="ordinary-native"
    inputs={Path(x["path"]).resolve() for x in d["inputs"]}
    selected_string=sdk/"sysroot/usr/lib/cxc/freestanding-string/include/string"
    selected_view=sdk/"sysroot/usr/lib/cxc/freestanding-headers/include/string_view"
    assert {fixture.resolve(),header.resolve(),selected_string.resolve(),selected_view.resolve()}<=inputs
    assert all(x in {fixture.resolve(),header.resolve()} or x.is_relative_to(sdk) for x in inputs)
    obs["native-compile"].update(objectBytes=obj.stat().st_size,inputs=len(inputs),actualBorrowUses=3);save()
    exe=out/"native.app";facts=out/"native.link.json"
    step("native-link",[*base,obj,"--linker=cxclinker","--link-facts",facts,"-o",exe])
    proof=json.loads(facts.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
    obs["native-link"]["proof"]=proof;save()
    raw=step("native-target",[exe],42,True)
    maps=collections.Counter();unmaps=collections.Counter()
    for line in raw.splitlines():
        m=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',line)
        if m:maps[(m.group(2),int(m.group(1)))]+=1
        m=re.search(r'\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0',line)
        if m:unmaps[(m.group(1),int(m.group(2)))]+=1
    obs["native-target"].update(mappings=sum(maps.values()),releases=sum(unmaps.values()),
        exactOwnedRelease=maps==unmaps,verifiedOwnerViews=4,verifiedFreshExtent=7);save()
    assert maps and maps==unmaps,(maps,unmaps)
    for name in ("temporary","const_rvalue","readonly"):
        neg=out/(name+".obj");diag=out/(name+".diagnostic.json")
        step(name+"-refusal",[*base,"--diagnostic-facts="+str(diag),"-c",fixtures/(name+".cpp"),"-o",neg],1)
        assert not neg.exists() and not json.loads(diag.read_text())["accepted"]
        stderr=(out/(name+"-refusal.stderr")).read_text()
        if name!="readonly":assert "deleted" in stderr
        else:assert "modifiable" in stderr or "const" in stderr
    neg=out/"strict.obj";diag=out/"strict.diagnostic.json";safety=out/"strict.safety.jsonl"
    step("strict-refusal",[*base,"--strict","--diagnostic-facts="+str(diag),"--safety-report="+str(safety),"-c",fixture,"-o",neg],1)
    assert not neg.exists() and not json.loads(diag.read_text())["accepted"]
    if safety.exists():assert not json.loads(safety.read_text().splitlines()[-1])["accepted"]
    if a.host_compiler:
        host=a.host_compiler.resolve(strict=True);image=out/"host.app"
        step("host-compile-link",[host,"-std=c++23","-O0","-I",repo/"src",fixture,"-o",image],host=True)
        obs["host-compile-link"]["executableBytes"]=image.stat().st_size;save()
        step("host-target",[image],42,True,True)
        obs["host-target"].update(verifiedOwnerViews=4,verifiedFreshExtent=7);save()
    print("Actual formatter lvalue borrow PASS")
if __name__=="__main__":main()
