#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC Native scalar numeric unit/model and Strict guard witness."""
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

SMIN,SMAX,UMAX=-(2**31),2**31-1,2**32-1
def integer(value,unsigned=False):
    if unsigned:return str(value)+"u"
    if value==SMIN:return "(-2147483647-1)"
    return str(value)
def trunc_div(a,b):
    return (abs(a)//abs(b))*(-1 if (a<0)!=(b<0) else 1)
def mathematical(op,a,b,lo,hi):
    if op in ("div","mod"):
        if not b:return "division_by_zero",0
        if lo<0 and a==lo and b==-1:return "overflow",0
        q=trunc_div(a,b)
        x=q if op=="div" else a-q*b
    elif op in ("shl","shr"):
        if a<0 or b<0 or b>=32:return "invalid_shift",0
        x=a*(2**b) if op=="shl" else a//(2**b)
    elif op=="add":x=a+b
    elif op=="sub":x=a-b
    elif op=="mul":x=a*b
    else:raise AssertionError(op)
    return ("ok",x) if lo<=x<=hi else ("overflow",0)

def program():
    lines=['#include "core_scalar_numeric_unit.cpp"','int main(){',
           'if(scalar_numeric_unit()!=0)return 90;',
           'int i=77;unsigned int u=77u;']
    counts=Counter();errors=Counter()
    def check(call,status,out,expected,unsigned,label):
        counts[label]+=1;errors[status]+=1
        lines.append(f'{out}=77{"u" if unsigned else ""};')
        lines.append(f'if({call}!=cx::ScalarNumericStatus::{status}||{out}!={integer(expected if status=="ok" else 77,unsigned)})return 91;')
    for unsigned,vals,lo,hi in (
        (False,[SMIN,SMIN+1,-65536,-1,0,1,65536,SMAX-1,SMAX],SMIN,SMAX),
        (True,[0,1,65535,65536,2**31,UMAX-1,UMAX],0,UMAX)):
        tag="u32" if unsigned else "i32";out="u" if unsigned else "i"
        for op in ("add","sub","mul","div","mod"):
            for x in vals:
                for y in vals:
                    status,v=mathematical(op,x,y,lo,hi)
                    check(f'cx::checked_{op}_{tag}({integer(x,unsigned)},{integer(y,unsigned)},{out})',
                          status,out,v,unsigned,tag+"_"+op)
        for op in ("shl","shr"):
            for x in vals:
                for y in (-1,0,1,15,16,30,31,32):
                    status,v=mathematical(op,x,y,lo,hi)
                    check(f'cx::checked_{op}_{tag}({integer(x,unsigned)},{integer(y)},{out})',
                          status,out,v,unsigned,tag+"_"+op)
        for op in ("add","sub","mul"):
            bounds=(2,10) if unsigned else (-10,10)
            for x in (bounds[0],bounds[0]+1,bounds[1]-1,bounds[1]):
                for y in ((0,1,3,UMAX) if unsigned else (SMIN,-11,-1,0,1,11,SMAX)):
                    math={"add":x+y,"sub":x-y,"mul":x*y}[op]
                    for mode in ("report_errors","preserve_range","saturate"):
                        if bounds[0]<=math<=bounds[1]:status,v="ok",math
                        elif mode=="preserve_range":status,v="ok",x
                        elif mode=="saturate":status,v="ok",min(max(math,bounds[0]),bounds[1])
                        else:status,v=("overflow" if math<lo or math>hi else "out_of_range"),0
                        check(f'cx::bounded_{op}_{tag}({integer(x,unsigned)},{integer(y,unsigned)},'
                              f'{integer(bounds[0],unsigned)},{integer(bounds[1],unsigned)},cx::ScalarNumberPolicy::{mode},{out})',
                              status,out,v,unsigned,tag+"_bounded_"+op)
    for x in (0,1,SMAX,SMAX+1,UMAX):
        status="ok" if x<=SMAX else "out_of_range"
        check(f'cx::checked_i32_from_u32({integer(x,True)},i)',status,"i",x,False,"i32_from_u32")
    for x in (SMIN,-1,0,1,SMAX):
        status="ok" if x>=0 else "out_of_range"
        check(f'cx::checked_u32_from_i32({integer(x)},u)',status,"u",x,True,"u32_from_i32")
    lines.append("return 42;}")
    return "\n".join(lines)+"\n",counts,errors

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--receipts",type=Path,required=True);p.add_argument("--strace",default="strace")
    args=p.parse_args();cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    tests=Path(__file__).resolve().parent;support=tests.parent/"support"
    args.work.mkdir(parents=True,exist_ok=True);args.receipts.mkdir(parents=True,exist_ok=True)
    receipts=args.receipts.resolve()
    with tempfile.TemporaryDirectory(prefix="s30-scalar-numeric-",dir=args.work) as td:
        root=Path(td).resolve()
        source=root/"numeric.cpp";generated,counts,errors=program();source.write_text(generated)
        (receipts/"numeric.cpp").write_text(generated)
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
            expected_header=support/"cx/core"/("scalar_numeric_bounds.hpp" if strict else "scalar_numeric.hpp")
            assert str(expected_header) in {row["path"] for row in dep["inputs"]},dep
            link_facts=receipts/(label+".link.json");exe=root/(label+".exe")
            invoke(label+"-link",[cxc,obj,"--backend=native","--compile-device=cpu","--linker=cxclinker",
                        f"--sysroot={sdk/'sysroot'}","--link-facts",link_facts,"-o",exe],0)
            facts=json.loads(link_facts.read_text())
            assert facts["proof"]["accepted"] and facts["proof"]["validatedImage"] and facts["proof"]["executableBytes"]==exe.stat().st_size
            invoke(label+"-run",[exe],42)
            if strict:
                policy,summary,diagnostics=safety_report(safety)
                assert policy["frontend"]=="CXCfronted" and policy["rulesScope"]=="native-language-rules-v1"
                assert summary["accepted"] and summary["errors"]==summary["unsafe"]==0 and not diagnostics
                assert summary["integerRuleChecks"]==summary["integerRuleProved"] and summary["integerRuleChecks"]>0
                return {"policy":policy,"summary":summary}
            assert not safety.exists()
            return {"objectBytes":obj.stat().st_size,"imageBytes":exe.stat().st_size}
        ordinary=compile_run(source,"ordinary")
        strict_source=tests/"core_scalar_numeric_strict.cpp"
        strict=compile_run(strict_source,"strict",True)
        unsafe=root/"unsafe.cpp";unsafe.write_text("int unsafe(int x){return x+1;}\nint main(){return unsafe(2147483647);}\n")
        bad_obj=root/"unsafe.obj";bad_report=receipts/"unsafe.safety.jsonl"
        invoke("unsafe-reject",[cxc,*flags,"--strict",f"--safety-report={bad_report}","-c",unsafe,"-o",bad_obj],None)
        assert not bad_obj.exists()
        _,summary,diagnostics=safety_report(bad_report)
        assert not summary["accepted"] and any(row["code"]=="CX3008" and row["line"]==1 for row in diagnostics),diagnostics
        wrong=root/"wrong.cpp";wrong.write_text('#include <cx/core/scalar_numeric.hpp>\nint main(){int out=0;cx::checked_add_i32(1u,2,out);return out;}\n')
        wrong_obj=root/"wrong.obj"
        rejection=invoke("mixed-type-reject",[cxc,*flags,"-c",wrong,"-o",wrong_obj],None)
        assert not wrong_obj.exists() and "deleted" in rejection.stderr.lower(),rejection.stderr
        print(json.dumps({"unitCases":17,"mathematicalCases":sum(counts.values()),"byOperation":counts,"statusCases":errors,
                          "ordinary":ordinary,"strict":strict,"unsafeDiagnostics":diagnostics,"observations":observations}))
if __name__=="__main__":main()

