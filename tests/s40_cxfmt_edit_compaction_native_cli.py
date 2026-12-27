#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter stable counted Edit compaction, direct Native."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","directory","before"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    source=repo/"tests/s40_cxfmt_edit_compaction_native.cpp";header=repo/"src/cxfmt_retain_edits.hpp"
    original=(a.before/"src/cxfmt.cpp").read_bytes();current=(repo/"src/cxfmt.cpp").read_bytes()
    expected=original
    pairs=[
        (b'#include "cxfmt_owned_view.hpp"\n',b'#include "cxfmt_owned_view.hpp"\n#include "cxfmt_retain_edits.hpp"\n'),
        (b"std::erase_if(markdown.edits,",b"detail::erase_matching_edits(markdown.edits,"),
        (b"std::erase_if(directives,",b"detail::erase_matching_edits(directives,")]
    for needle,replacement in pairs:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert current==expected and original.count(b"std::erase_if(")==2
    assert b"return edit.range.begin < bounds.begin || edit.range.end > bounds.end;" in current
    assert b"return edit.range.begin == formatted_range->end;" in current
    public=repo/"src/cxfmt.hpp"
    assert public.read_bytes()==(a.before/"src/cxfmt.hpp").read_bytes()
    assert b"struct Edit { ByteRange range; std::string replacement; };" in public.read_bytes()
    assert b"if (write != read) edits[write] = std::move(edits[read]);" in header.read_bytes()
    assert b"if (write != size) edits.erase(edits.begin() + write, edits.end());" in header.read_bytes()
    boundary={"scope":"actual-cxfmt-edit-compaction-source-boundary","oldBytes":len(original),
        "newBytes":len(current),"directInclude":1,"exactPredicateCalls":2,"otherBytesIdentical":True,"publicEditExact":True}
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
    obj=out/"compact.obj";dep=out/"dependencies.json";typed=out/"typed.json";diag=out/"diagnostic.json";app=out/"compact.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,header,public}<=paths
    assert all(x in {source,header,public} or x.is_relative_to(sdk) for x in paths)
    assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk,write")
    assert q.stdout==b"BEBEBEBEBE" and not q.stderr and "brk(" not in raw
    phase=False;phases=0;inside_maps=0;inside_releases=0
    for line in raw.splitlines():
        if re.search(r'\bwrite\(1, "B", 1\)\s+=\s+1',line):
            assert not phase;phase=True;phases+=1
        elif re.search(r'\bwrite\(1, "E", 1\)\s+=\s+1',line):
            assert phase;phase=False
        elif phase:
            if "mmap(" in line:inside_maps+=1
            if "munmap(" in line:inside_releases+=1
    assert not phase and phases==5 and inside_maps==0,(phases,inside_maps)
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
    observation={"scope":"actual-native-cxfmt-edit-compaction","boundary":boundary,"actions":rows,
        "objectBytes":obj.stat().st_size,"actualInputs":len(paths),"link":proof,
        "exactCompactionCases":5,"predicateCalls":15,"compactionPhases":phases,"compactionMappings":inside_maps,"compactionReleases":inside_releases,
        "actualMappings":sum(maps.values()),"actualReleases":sum(unmaps.values()),
        "actualMappedBytes":sum(size*count for (address,size),count in maps.items())}
    (out/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
if __name__=="__main__":main()
