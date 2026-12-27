#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter concrete stable include-order merge, direct Native."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","directory","before"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    source=repo/"tests/s40_cxfmt_include_stable_order_native.cpp";header=repo/"src/cxfmt_include_order.hpp"
    original=(a.before/"src/cxfmt_includes.cpp").read_bytes();current=(repo/"src/cxfmt_includes.cpp").read_bytes()
    start=original.index(b"struct Line {\n");end=original.index(b"};\n",start)+3
    line=original[start:end]
    start=original.index(b"bool less_include(");end=original.index(b"\n}\n",start)+3
    cmp=original[start:end]
    expected=original.replace(line,b"using detail::include_order::Line;\n").replace(cmp,b"")
    expected=expected.replace(b'#include "cxfmt_internal.hpp"\n',b'#include "cxfmt_internal.hpp"\n#include "cxfmt_include_order.hpp"\n')
    needle=b"        std::stable_sort(ordered.begin(), ordered.end(), less_include);\n"
    assert expected.count(needle)==1
    expected=expected.replace(needle,b"        detail::include_order::stable_order(ordered);\n")
    assert current==expected and len(original)==5204
    h=header.read_bytes()
    assert line in h and cmp.replace(b"bool less_include(",b"inline bool less_include(") in h
    assert h.count(b"std::vector<Line> scratch(n);")==1 and b"ordered.swap(scratch);" in h
    assert b"width=width>n/2?n:width*2;" in h
    assert b"const auto mid=lo+((n-lo)<width?(n-lo):width);" in h
    assert b"const auto hi=mid+((n-mid)<width?(n-mid):width);" in h
    assert b"if (less_include(ordered[r],ordered[l])) scratch[k++]=ordered[r++];\n                else scratch[k++]=ordered[l++];" in h
    observer="tests/s40_native_cxfmt_module_imports_frontier_cli.py"
    previous=(a.before/observer).read_bytes()
    old_size=b'"include-sort":'+str(len(original)).encode()+b'}[a.unit] and a.core_observation'
    new_size=b'"include-sort":'+str(len(current)).encode()+b'}[a.unit] and a.core_observation'
    assert previous.count(old_size)==1 and (repo/observer).read_bytes()==previous.replace(old_size,new_size)
    boundary={"scope":"actual-cxfmt-stable-include-source-boundary","oldBytes":len(original),
        "newBytes":len(current),"exactLineAndComparator":True,"oneScratchOwner":True,"leftWinsTies":True,
        "checkedMergeExtents":True,"sameClassificationRangesAndSeparators":True,"otherBytesIdentical":True}
    (out/"boundary.json").write_text(json.dumps(boundary,indent=2)+"\n")
    flags=[driver,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk/'sysroot'}",
           "-O0","-ffreestanding","-nostdinc","-nostdinc++","--sdk-component=freestanding-runtime"]
    rows=[];env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):env.pop(key,None)
    tracer=Path(shutil.which("strace")).resolve(strict=True)
    def run(label,argv,expected,trace_calls="execve,execveat,connect",inject=None):
        start=time.monotonic_ns();trace=out/(label+".trace")
        command=[str(tracer),"-f","-qq","-e","trace="+trace_calls,"-s","8192","-o",str(trace)]
        if inject:command+=["-e","inject="+inject]
        q=subprocess.run([*command,*map(str,argv)],cwd=out,env=env,capture_output=True,timeout=180)
        elapsed=time.monotonic_ns()-start;(out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
        rows.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":elapsed,"executed":executed,"injection":inject})
        (out/"events.json").write_text(json.dumps(rows,indent=2)+"\n")
        assert executed==[str(argv[0])] and "execveat(" not in raw and "connect(" not in raw and q.returncode==expected,(label,q.returncode,q.stderr)
        return raw,q
    obj=out/"order.obj";dep=out/"dependencies.json";typed=out/"typed.json";diag=out/"diagnostic.json";app=out/"order.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,header}<=paths
    assert all(x in {source,header} or x.is_relative_to(sdk) for x in paths)
    assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk,write")
    assert q.stdout==b"BEBEBEBEBE" and not q.stderr and "brk(" not in raw
    phase=False;phases=[];inside_maps=0;inside_releases=0
    for line in raw.splitlines():
        if re.search(r'\bwrite\(1, "B", 1\)\s+=\s+1',line):
            assert not phase;phase=True;inside_maps=0;inside_releases=0
        elif re.search(r'\bwrite\(1, "E", 1\)\s+=\s+1',line):
            assert phase;phase=False;phases.append([inside_maps,inside_releases])
        elif phase:
            if "mmap(" in line:inside_maps+=1
            if "munmap(" in line:inside_releases+=1
    assert not phase and phases==[[0,0],[0,0],[0,0],[1,1],[1,1]],phases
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
    failure_raw,failure=run("scratch-failure",[app,"scratch-failure"],42,
        "execve,execveat,connect,mmap,munmap,brk,write","mmap:error=ENOMEM:when=2")
    assert failure.stdout==b"BC" and not failure.stderr and "brk(" not in failure_raw
    failure_lines=failure_raw.splitlines()
    alloc=[(n,line) for n,line in enumerate(failure_lines) if "mmap(" in line]
    assert len(alloc)>=2,alloc
    first=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',alloc[0][1])
    second=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+-1 ENOMEM .*INJECTED',alloc[1][1])
    assert first and second and first[1]==second[1],alloc[:2]
    begin=[n for n,line in enumerate(failure_lines) if re.search(r'\bwrite\(1, "B", 1\)\s+=\s+1',line)]
    caught=[n for n,line in enumerate(failure_lines) if re.search(r'\bwrite\(1, "C", 1\)\s+=\s+1',line)]
    assert len(begin)==len(caught)==1 and alloc[0][0]<begin[0]<alloc[1][0]<caught[0]
    assert sum("INJECTED" in line for line in failure_lines)==1
    fm=Counter();fu=Counter()
    for n,line in enumerate(failure_lines):
        if "mmap(" in line and n!=alloc[1][0]:
            m=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',line)
            assert m,line
            fm[(m[2],int(m[1]))]+=1
        if "munmap(" in line:
            m=re.search(r'\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0',line)
            assert m,line
            fu[(m[1],int(m[2]))]+=1
    assert fm==fu,(fm,fu)
    observation={"scope":"actual-native-stable-include-order","boundary":boundary,"actions":rows,
        "objectBytes":obj.stat().st_size,"actualInputs":len(paths),"link":proof,
        "exactOrderingCases":5,"largeExactRecords":4097,"sortPhases":phases,"scratchFailureUnchangedOwner":True,"scratchFailureMapExtent":int(second[1]),"scratchFailureSuccessfulMaps":sum(fm.values()),"scratchFailureSuccessfulReleases":sum(fu.values()),
        "actualMappings":sum(maps.values()),"actualReleases":sum(unmaps.values()),
        "actualMappedBytes":sum(size*count for (address,size),count in maps.items())}
    (out/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
if __name__=="__main__":main()
