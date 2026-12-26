#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected Native JSON fixed-width hex formatter, no vendor-body claim."""
import argparse,json,os,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent;out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    source=Path(__file__).resolve().parent/"s40_json_hex_native.cpp";owned=source.parent.parent/"support/cx/json_hex.hpp"
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk/'sysroot'}","-O0","-ffreestanding","--sdk-component=freestanding-runtime"]
    rows=[]
    def run(label,argv,expected):
        start=time.monotonic_ns();trace=out/(label+".trace")
        q=subprocess.run(["strace","-f","-qq","-e","trace=execve,execveat,connect,mmap,munmap,write","-s","8192","-o",str(trace),*map(str,argv)],cwd=out,env={**os.environ,"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-start;(out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        rows.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":elapsed,"executed":executed});(out/"observations.json").write_text(json.dumps(rows,indent=2))
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw and q.returncode==expected,(label,q.returncode,q.stderr)
        return q
    obj=out/"hex.obj";dep=out/"dependencies.json";typed=out/"typed.json";app=out/"hex.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,owned}<=paths and t["accepted"] and t["safety"]=="ordinary-native"
    assert obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"];assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size and proof["sdkOutputMembersSelected"]==1
    q=run("target",[app],42)
    assert q.stdout==b"JSON_HEX_NATIVE_PASS bytes:256 units:65536 pairs:3\n" and not q.stderr
    raw=(out/"target.trace").read_text()
    writes=re.findall(r"\bwrite\(1, .*?\)\s+= (\d+)$",raw,re.M)
    mappings=re.findall(r"\bmmap\(NULL, (\d+), .*?\)\s+= (0x[0-9a-f]+)$",raw,re.M)
    releases=re.findall(r"\bmunmap\((0x[0-9a-f]+), (\d+)\)\s+= 0$",raw,re.M)
    assert sum(map(int,writes))==len(q.stdout)
    (out/"target-work.json").write_text(json.dumps({"stdoutBytes":len(q.stdout),"stdoutWriteCalls":len(writes),"mappedExtents":mappings,"releasedExtents":releases,"testedByteCases":256,"testedUnitCases":65536,"testedPairCases":3},indent=2))

    print("S40_JSON_HEX_NATIVE_PASS actions=3")
if __name__=="__main__":main()
