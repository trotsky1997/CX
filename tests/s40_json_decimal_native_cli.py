#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical decimal bridge, explicit proved provider or matching selected install."""
import argparse,json,os,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--compiler",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--provider",type=Path);p.add_argument("--installed",action="store_true")
    a=p.parse_args();assert bool(a.provider)!=a.installed
    driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent;out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    source=Path(__file__).resolve().parent/"s40_json_decimal_native.cpp";owned=source.parent.parent/"support/cx/json_decimal.hpp"
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk/'sysroot'}","-O0","-ffreestanding","--sdk-component=freestanding-runtime"]
    if a.installed:
        include=sdk/"sysroot/usr/lib/cxc/freestanding-cstdlib/include"
        header=include/"cx/float_parse.hpp";assert header.is_file();provider=[]
        public_headers={include/"cstdlib",include/"cx/freestanding_cstdlib.hpp",header}
        assert all(path.is_file() for path in public_headers)
        flags+=["-DCX_JSON_DECIMAL_INSTALLED=1"]
    else:
        provider=[a.provider.resolve(strict=True)];header=source.parent.parent.parent/"cxc-source/sdk/runtime/include/cx/float_parse.hpp";assert header.is_file()
        overlay=out/"overlay";(overlay/"cx").mkdir(parents=True);(overlay/"cx/float_parse.hpp").symlink_to(header);flags+=["-I",overlay]
        assert provider[0].read_bytes().startswith(b"\x7fELF")
    rows=[]
    def run(label,argv,expected):
        start=time.monotonic_ns();trace=out/(label+".trace")
        q=subprocess.run(["strace","-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],cwd=out,env={**os.environ,"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-start;(out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        rows.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":elapsed,"executed":executed});(out/"observations.json").write_text(json.dumps(rows,indent=2))
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw and q.returncode==expected,(label,q.returncode,q.stderr)
        return q
    obj=out/"bridge.obj";dep=out/"dependencies.json";typed=out/"typed.json";app=out/"bridge.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,owned,header.resolve()}<=paths and t["accepted"] and t["safety"]=="ordinary-native"
    if a.installed:assert {path.resolve() for path in public_headers}<=paths
    assert obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,*provider,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"];assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    assert proof["sdkOutputMembersSelected"]==1 and proof["sdkErrnoMembersSelected"]==1
    if a.installed:assert proof["sdkCstdlibMembersDecoded"]==4 and proof["sdkCstdlibMembersSelected"]>=1
    q=run("target",[app],42)
    expected=b"JSON_DECIMAL_NATIVE_BRIDGE_PASS cases=12\n"
    if a.installed:expected+=b"selected cstdlib public aliases=3\n"
    assert q.stdout==expected and not q.stderr
    print(f"S40_JSON_DECIMAL_NATIVE_BRIDGE_PASS observations={len(rows)} installed={a.installed}")
if __name__=="__main__":main()
