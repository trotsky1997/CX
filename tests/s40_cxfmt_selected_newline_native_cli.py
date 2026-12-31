#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual formatter selected static-literal newline view, direct Native."""
import argparse,json,os,re,shutil,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("compiler","directory","before"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();driver=a.compiler.resolve(strict=True);sdk=driver.parent.parent
    repo=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    source=repo/"tests/s40_cxfmt_selected_newline_native.cpp";header=repo/"src/cxfmt_selected_newline.hpp"
    original=(a.before/"src/cxfmt.cpp").read_bytes();current=(repo/"src/cxfmt.cpp").read_bytes()
    start=original.index(b"std::string selected_newline(")
    end=original.index(b"\n}\n",start)+3
    body=original[start:end]
    expected=original[:start]+original[end:]
    assert expected.count(b'#include "cxfmt_retain_edits.hpp"\n')==1
    assert expected.count(b"const auto newline = selected_newline(source, style);")==1
    expected=expected.replace(b'#include "cxfmt_retain_edits.hpp"\n',b'#include "cxfmt_retain_edits.hpp"\n#include "cxfmt_selected_newline.hpp"\n')
    expected=expected.replace(b"const auto newline = selected_newline(source, style);",b"const auto newline = detail::selected_newline(source, style);")
    assert current==expected
    assert body.replace(b"std::string selected_newline(",b"inline std::string_view selected_newline(") in header.read_bytes()
    assert current.count(b"style, newline)")==4 and current.count(b"style,newline)")==5
    consumers={"src/cxfmt_internal.hpp":3,"src/cxfmt_cpp2.hpp":1,"src/cxfmt_initializer_layout.hpp":1,
      "src/cxfmt_module_imports.hpp":1,"src/cxfmt_cpp29_requires_groups.hpp":1,
      "src/cxfmt_cpp_contract_layout.hpp":1,"src/cxfmt_json_layout.hpp":1,"src/cxfmt.hpp":0}
    for name,count in consumers.items():
        actual=(repo/name).read_bytes()
        assert actual==(a.before/name).read_bytes()
        assert actual.count(b"std::string_view newline")==count
    boundary={"scope":"actual-cxfmt-static-newline-source-boundary","oldBytes":len(original),
        "newBytes":len(current),"sameLiteralSelectionBody":True,"existingViewConsumers":9,"otherBytesIdentical":True}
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
    obj=out/"newline.obj";dep=out/"dependencies.json";typed=out/"typed.json";diag=out/"diagnostic.json";app=out/"newline.app";link=out/"link.json"
    run("compile",[*flags,f"--dependency-facts={dep}",f"--typed-facts={typed}",f"--diagnostic-facts={diag}","-c",source,"-o",obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text());paths={Path(x["path"]).resolve() for x in d["inputs"]}
    assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size and {source,header,repo/"src/cxfmt.hpp"}<=paths
    assert all(x in {source,header,repo/"src/cxfmt.hpp"} or x.is_relative_to(sdk) for x in paths)
    assert t["accepted"] and t["safety"]=="ordinary-native" and obj.read_bytes().startswith(b"\x7fELF")
    run("link",[*flags,obj,"--linker=cxclinker","--link-facts",link,"-o",app],0)
    proof=json.loads(link.read_text())["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==app.stat().st_size
    raw,q=run("target",[app],42,"execve,execveat,connect,mmap,munmap,brk")
    assert not q.stdout and not q.stderr and not re.search(r"\b(?:mmap|munmap|brk)\(",raw),raw
    observation={"scope":"actual-native-cxfmt-selected-newline","boundary":boundary,"actions":rows,
        "objectBytes":obj.stat().st_size,"actualInputs":len(paths),"link":proof,"exactNewlineCases":17,"staticLiteralDetachment":True,"runtimeAllocationCalls":0}
    (out/"observation.json").write_text(json.dumps(observation,indent=2)+"\n")
    print(json.dumps(observation))
if __name__=="__main__":main()
