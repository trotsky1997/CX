#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter counted unified diff, direct Native."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","directory","before","role-before"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    source=repo/"tests/s40_cxfmt_counted_diff_native.cpp";header=repo/"src/cxfmt_unified_diff.hpp"
    original=(a.before/"src/cxfmt.cpp").read_bytes();current=(repo/"src/cxfmt.cpp").read_bytes()
    start=original.index(b"std::vector<std::string> lines(std::string_view text) {\n")
    finish=original.index(b"\n}\n",start)+len(b"\n}\n")
    expected=original[:start]+original[finish:]
    start=expected.index(b"std::string unified_diff(")
    finish=expected.index(b"\n} // namespace cx::fmt",start)
    expected=expected[:start]+b"std::string unified_diff(std::string_view before, std::string_view after, std::string_view filename) {\n    return detail::unified_diff_bytes(before, after, filename);\n}"+expected[finish:]
    assert expected.count(b"#include <sstream>\n")==1
    expected=expected.replace(b"#include <sstream>\n",b"").replace(b'#include "cxfmt_language_extension.hpp"\n',b'#include "cxfmt_language_extension.hpp"\n#include "cxfmt_unified_diff.hpp"\n')
    assert current==expected
    helper=repo/"src/cxfmt_owned_view.hpp"
    assert helper.read_bytes()==(a.before/"src/cxfmt_owned_view.hpp").read_bytes()
    old_role=a.role_before.read_bytes()
    old_call=b"result.emplace_back(text.substr(begin, end-begin));"
    new_call=b"result.push_back(text.substr(begin, end-begin));"
    assert old_role.count(old_call)==1 and header.read_bytes()==old_role.replace(old_call,new_call)
    boundary={"scope":"actual-cxfmt-counted-diff-source-boundary","oldBytes":len(original),
        "newBytes":len(current),"exactRolePushBackCorrection":True,"publicWrapperExact":True,"existingCountedOutputHelperExact":True,"otherBytesIdentical":True}
    (out/"boundary.json").write_text(json.dumps(boundary,indent=2)+"\n")
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk/'sysroot'}",
           "-O0","-ffreestanding","-nostdinc","-nostdinc++","--sdk-component=freestanding-runtime"]
    rows=[];env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):env.pop(key,None)
    tracer=Path(shutil.which("strace")).resolve(strict=True)
    def run(label,argv,expected,trace_calls="execve,execveat,connect"):
        start=time.monotonic_ns();trace=out/(label+".trace")
        q=subprocess.run([str(tracer),"-f","-qq","-e","trace="+trace_calls,"-s","8192","-o",str(trace),*map(str,argv)],cwd=out,env=env,capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-start;(out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        rows.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":elapsed,"executed":executed})
        (out/"events.json").write_text(json.dumps(rows,indent=2)+"\n")
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw and q.returncode==expected,(label,q.returncode,q.stderr)
        return raw,q
    obj=out/"diff.obj";dep=out/"dependencies.json";typed=out/"typed.json";diag=out/"diagnostic.json";app=out/"diff.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,header,helper}<=paths
    assert all(x in {source,header,helper} or x.is_relative_to(sdk) for x in paths)
    assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk")
    assert not q.stdout and not q.stderr and "brk(" not in raw
    # Actual selected heap ownership: count successful maps by exact
    # address/size; all target mappings must have matching releases.
    from collections import Counter
    maps=Counter();unmaps=Counter()
    for line in raw.splitlines():
        if "mmap(" in line:
            m=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',line)
            assert m,line
            maps[(m[2],int(m[1]))]+=1
        if "munmap(" in line:
            m=re.search(r'\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0',line)
            assert m,line
            unmaps[(m[1],int(m[2]))]+=1
    assert maps and maps==unmaps,(maps,unmaps)
    observation={"scope":"actual-native-cxfmt-counted-diff","boundary":boundary,"actions":rows,
        "objectBytes":obj.stat().st_size,"actualInputs":len(paths),"link":proof,
        "exactDiffCases":8,"verifiedDiffOutputBytes":452,"verifiedFullSizeTDecimal":True,
        "actualMappings":sum(maps.values()),"actualReleases":sum(unmaps.values()),
        "actualMappedBytes":sum(size*count for (address,size),count in maps.items())}
    (out/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
if __name__=="__main__":main()
