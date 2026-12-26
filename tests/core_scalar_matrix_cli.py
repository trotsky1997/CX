#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native fixed scalar matrix and physical Strict storage witness."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time
from s01_native_first_dogfood_cli import safety_report

ARRAY_FIELDS=("arrayAliasChecks","arrayLayoutChecks","arrayLifetimeChecks","arrayBoundsChecks",
              "arrayReadChecks","arrayWriteChecks","arrayPhysicalRegions")

def program():
    lines=['#include "core_scalar_matrix_unit.cpp"','int main(){',
           'if(scalar_matrix_unit()!=0)return 90;',
           'cx::ScalarMatrix m;int value=-999;']
    counts=Counter()
    def expect(expr,kind):
        counts[kind]+=1
        lines.append(f'if(!({expr}))return 91;')
    for rows in range(1,5):
        for cols in range(1,5):
            n=rows*cols
            expect(f'm.reset({rows}u,{cols}u,-7)',"reset")
            expect(f'm.rows()=={rows}u&&m.columns()=={cols}u&&m.size()=={n}u&&m.capacity()==16u',"shape")
            for r in range(rows):
                for c in range(cols):
                    expect(f'm.get({r}u,{c}u,value)&&value==-7',"initialRead")
                    expect(f'm.set({r}u,{c}u,{100*rows+10*cols+4*r+c})',"set")
            for r in range(rows):
                for c in range(cols):
                    expect(f'm.get({r}u,{c}u,value)&&value=={100*rows+10*cols+4*r+c}',"read")
            lines.append("value=-999;")
            expect(f'!m.get({rows}u,0u,value)&&value==-999',"invalidRead")
            expect(f'!m.set(0u,{cols}u,999)',"invalidWrite")
            expect(f'm.transpose()=={n}u&&m.rows()=={cols}u&&m.columns()=={rows}u',"transpose")
            counts["committedTransposeWrites"]+=n
            for r in range(rows):
                for c in range(cols):
                    expect(f'm.get({c}u,{r}u,value)&&value=={100*rows+10*cols+4*r+c}',"transposedRead")
            expect(f'm.transpose()=={n}u&&m.rows()=={rows}u&&m.columns()=={cols}u',"transpose")
            counts["committedTransposeWrites"]+=n
            for r in range(rows):
                for c in range(cols):
                    expect(f'm.get({r}u,{c}u,value)&&value=={100*rows+10*cols+4*r+c}',"roundTripRead")
    lines.append('return 42;}')
    return "\n".join(lines)+"\n",counts

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--receipts",type=Path,required=True);p.add_argument("--strace",default="strace")
    args=p.parse_args();cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    tests=Path(__file__).resolve().parent;support=tests.parent/"support"
    args.work.mkdir(parents=True,exist_ok=True);args.receipts.mkdir(parents=True,exist_ok=True)
    receipts=args.receipts.resolve()
    with tempfile.TemporaryDirectory(prefix="s31-scalar-matrix-",dir=args.work) as td:
        root=Path(td).resolve();source=root/"matrix.cpp"
        generated,counts=program();source.write_text(generated);(receipts/"matrix.cpp").write_text(generated)
        flags=["--backend=native","--target=linux","--compile-device=cpu","-std=c++23","-O0",
               "-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}","-I",str(support),"-I",str(tests)]
        observations=[]
        def invoke(label,command,status):
            trace=receipts/(label+".trace");start=time.monotonic_ns()
            run=subprocess.run([args.strace,"-f","-s","8192","-e","trace=execve,openat,connect","-o",str(trace),*map(str,command)],
                cwd=root,env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"},capture_output=True,text=True,timeout=240)
            (receipts/(label+".stdout")).write_text(run.stdout);(receipts/(label+".stderr")).write_text(run.stderr)
            rows=[r for r in trace.read_text().splitlines() if "execve(" in r and re.search(r"= 0$",r)]
            assert run.returncode==status if status is not None else run.returncode!=0,(label,run.returncode,run.stdout,run.stderr)
            assert len(rows)==1 and str(command[0]) in rows[0],rows
            observations.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-start,"exec":rows})
            return run
        def compile_run(src,label,strict=False):
            obj=root/(label+".obj");deps=receipts/(label+".dependencies.json");safety=receipts/(label+".safety.jsonl")
            options=[f"--safety-report={safety}","--strict"] if strict else []
            invoke(label+"-compile",[cxc,*flags,*options,f"--dependency-facts={deps}","-c",src,"-o",obj],0)
            assert obj.is_file() and obj.stat().st_size>0
            dep=json.loads(deps.read_text());assert dep["accepted"] and dep["source"]==str(src)
            paths={row["path"] for row in dep["inputs"]}
            assert str(support/"cx/core/scalar_matrix_storage.hpp") in paths
            if not strict:
                assert str(support/"cx/core/scalar_matrix.hpp") in paths
                assert str(support/"cx/core/scalar_numeric_bounds.hpp") in paths
            link_facts=receipts/(label+".link.json");exe=root/(label+".exe")
            invoke(label+"-link",[cxc,obj,"--backend=native","--compile-device=cpu","--linker=cxclinker",
                    f"--sysroot={sdk/'sysroot'}","--link-facts",link_facts,"-o",exe],0)
            facts=json.loads(link_facts.read_text());proof=facts["proof"]
            assert proof["accepted"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
            invoke(label+"-run",[exe],42)
            observed={"objectBytes":obj.stat().st_size,"imageBytes":exe.stat().st_size}
            if strict:
                policy,summary,diagnostics=safety_report(safety)
                assert policy["frontend"]=="CXCfronted" and policy["coreArrayScope"]=="native-core-fixed-array-v1"
                assert summary["accepted"] and summary["errors"]==summary["unsafe"]==0 and not diagnostics
                assert all(type(summary.get(k)) is int and summary[k]>0 for k in ARRAY_FIELDS),summary
                assert summary["arrayPhysicalRegions"]==16 and summary["arrayBoundsChecks"]>=5
                assert summary["arrayReadChecks"]>=3 and summary["arrayWriteChecks"]>=2
                observed.update(policy=policy,summary=summary)
            else:assert not safety.exists()
            return observed
        ordinary=compile_run(source,"ordinary")
        strict=compile_run(tests/"core_scalar_matrix_strict.cpp","strict",True)
        results={}
        prefix="#include <cx/core/scalar_matrix_storage.hpp>\n"
        init="cx::ScalarMatrixStorage cells={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};"
        negatives=(
            ("literal-oob",prefix+f"int main(){{{init}return cells[16];}}\n","CX3001",False),
            ("unknown-index",prefix+f"int read(unsigned int i){{{init}return cells[i];}}\nint main(){{return read(1u);}}\n","CX3003",True),
            ("uninitialized",prefix+"int main(){cx::ScalarMatrixStorage cells;cells[0]=19;return cells[1];}\n","CXN0001",True))
        for label,text,code,unsupported in negatives:
            bad=root/(label+".cpp");bad.write_text(text);(receipts/(label+".cpp")).write_text(text)
            obj=root/(label+".obj");safety=receipts/(label+".safety.jsonl")
            invoke(label,[cxc,*flags,"--strict",f"--safety-report={safety}","-c",bad,"-o",obj],None)
            assert not obj.exists()
            policy,summary,diagnostics=safety_report(safety)
            assert policy["coreArrayScope"]=="native-core-fixed-array-v1" and not summary["accepted"]
            matching=[row for row in diagnostics if row["code"]==code and row["unsupported"] is unsupported and row["line"]==2]
            assert matching,(label,diagnostics)
            results[label]=matching
        wrong=root/"mixed.cpp";wrong.write_text('#include <cx/core/scalar_matrix.hpp>\nint main(){cx::ScalarMatrix m;return m.reset(1,2u,0);}\n')
        obj=root/"mixed.obj"
        run=invoke("mixed-dimension",[cxc,*flags,"-c",wrong,"-o",obj],None)
        assert not obj.exists() and "deleted" in run.stderr.lower()
        print(json.dumps({"unitCases":16,"shapes":16,"modelWork":counts,"ordinary":ordinary,
            "strict":strict,"negativeDiagnostics":results,"observations":observations}))
if __name__=="__main__":main()

