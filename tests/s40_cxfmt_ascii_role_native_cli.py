#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter ASCII byte roles, direct Native."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","directory","before"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    source=repo/"tests/s40_cxfmt_ascii_role_native.cpp";header=repo/"src/cxfmt_ascii.hpp"
    roles={'src/cxfmt_markdown.cpp': {'std::isspace(static_cast<unsigned char>(s.front()))': 'detail::formatter_ascii_space(static_cast<unsigned char>(s.front()))', 'std::isspace(static_cast<unsigned char>(s.back()))': 'detail::formatter_ascii_space(static_cast<unsigned char>(s.back()))', 'std::tolower(static_cast<unsigned char>(c))': 'detail::formatter_ascii_fold_lower(static_cast<unsigned char>(c))'}, 'src/cxfmt_cpp29_requires_groups.cpp': {'std::isspace(c) != 0': 'formatter_ascii_space(c)', 'std::islower(c)': 'formatter_ascii_lower(c)', 'std::isupper(c)': 'formatter_ascii_upper(c)', 'std::isalnum(c)': 'formatter_ascii_alnum(c)'}, 'src/cxfmt_capnp.cpp': {'std::isalpha(static_cast<unsigned char>(c))': 'formatter_ascii_alpha(static_cast<unsigned char>(c))', 'std::isdigit(static_cast<unsigned char>(c))': 'formatter_ascii_digit(static_cast<unsigned char>(c))', 'std::isalnum(static_cast<unsigned char>(c))': 'formatter_ascii_alnum(static_cast<unsigned char>(c))', 'std::isspace(static_cast<unsigned char>(c))': 'formatter_ascii_space(static_cast<unsigned char>(c))'}}
    boundary=[]
    for rel,changes in roles.items():
        original=(a.before/rel).read_text();expected=original
        assert expected.count("#include <cctype>\n")==1
        expected=expected.replace("#include <cctype>\n",'#include "cxfmt_ascii.hpp"\n')
        for old,new in changes.items():
            assert expected.count(old)==1
            expected=expected.replace(old,new)
        assert (repo/rel).read_text()==expected
        boundary.append({"source":rel,"oldBytes":len(original.encode()),"newBytes":len(expected.encode()),"roleCalls":len(changes)})
    assert sum(r["roleCalls"] for r in boundary)==11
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
    obj=out/"ascii.obj";dep=out/"dependencies.json";typed=out/"typed.json";diag=out/"diagnostic.json";app=out/"ascii.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,header}<=paths
    assert all(x in {source,header} or x.is_relative_to(sdk) for x in paths)
    assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk")
    assert not q.stdout and not q.stderr and not re.search(r"\b(?:mmap|munmap|brk)\(",raw),raw
    observation={"scope":"actual-native-cxfmt-ascii-role-batch","boundary":boundary,"actions":rows,
        "objectBytes":obj.stat().st_size,"actualInputs":len(paths),"link":proof,"testedBytes":256,
        "roles":11,"spaces":6,"lowers":26,"uppers":26,"digits":10,"alphas":52,"alnums":62,"folded":26,"runtimeAllocationCalls":0}
    (out/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
if __name__=="__main__":main()
