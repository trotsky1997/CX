#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe actual selected Native counted byte input, not vendor JSON acceptance."""
import argparse,json,os,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent;out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    source=Path(__file__).resolve().parent/"s40_json_bytes_native.cpp";owned=source.parent.parent/"support/cx/json_bytes.hpp"
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk/'sysroot'}","-O0","-ffreestanding","--sdk-component=freestanding-runtime"]
    rows=[]
    def run(label,argv,expected):
        start=time.monotonic_ns();trace=out/(label+".trace")
        r=subprocess.run(["strace","-f","-qq","-e","trace=execve,execveat,connect,openat,read,write,close,mmap,munmap","-s","8192","-o",str(trace),*map(str,argv)],cwd=out,env={**os.environ,"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-start;(out/(label+".stdout")).write_bytes(r.stdout);(out/(label+".stderr")).write_bytes(r.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        rows.append({"label":label,"argv":list(map(str,argv)),"rc":r.returncode,"elapsedNs":elapsed,"executed":executed});(out/"observations.json").write_text(json.dumps(rows,indent=2))
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw and r.returncode==expected,(label,r.returncode,r.stderr)
        return r,raw
    obj=out/"bytes.obj";dep=out/"dependencies.json";typed=out/"typed.json";app=out/"bytes.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,owned}<=paths and t["accepted"] and t["safety"]=="ordinary-native"
    assert obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"];assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    assert proof["sdkOutputMembersSelected"]==1 and proof["sdkStdioMembersSelected"]>0
    payload=out/"payload.bin";original=b"A\0BCDEF\n";payload.write_bytes(original)
    r,trace=run("target",[app],42)
    assert r.stdout==b"JSON_BYTES_NATIVE_PASS exact=8 probe=1 rollback=2 empty=1\n" and not r.stderr
    assert payload.read_bytes()==original and (out/"empty.bin").read_bytes()==b""
    assert len([line for line in trace.splitlines() if '"payload.bin"' in line and "openat(" in line])==2
    assert len([line for line in trace.splitlines() if '"empty.bin"' in line and "openat(" in line])==2
    print("S40_JSON_BYTES_NATIVE_PASS actions=3")
if __name__=="__main__":main()
