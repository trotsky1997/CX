#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual bounded Native regex facade and independent finite-position oracle."""
import argparse
from collections import Counter
from functools import lru_cache
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

EPS=("eps",)
ANY=("any",)
BEGIN=("begin",)
END=("end",)
def lit(b):return ("lit",b)
def seq(*nodes):return ("seq",*nodes)
def alt(*nodes):return ("alt",*nodes)
def star(node):return ("star",node)
def plus(node):return seq(node,star(node))
def opt(node):return alt(EPS,node)

# Mathematical language semantics on finite positions in the same input.
# Never uses host regex matching; epsilon repetitions terminate on dedup.
@lru_cache(maxsize=None)
def ends(node,text,pos):
    op=node[0]
    if op=="eps":return frozenset((pos,))
    if op=="begin":return frozenset((pos,)) if pos==0 else frozenset()
    if op=="end":return frozenset((pos,)) if pos==len(text) else frozenset()
    if op=="lit":return frozenset((pos+1,)) if pos<len(text) and text[pos]==node[1] else frozenset()
    if op=="any":return frozenset((pos+1,)) if pos<len(text) and text[pos]!=10 else frozenset()
    if op=="alt":return frozenset(q for child in node[1:] for q in ends(child,text,pos))
    if op=="seq":
        positions={pos}
        for child in node[1:]:
            positions={q for p in positions for q in ends(child,text,p)}
        return frozenset(positions)
    if op=="star":
        reached={pos};pending=[pos]
        while pending:
            for q in ends(node[1],text,pending.pop()):
                if q not in reached:reached.add(q);pending.append(q)
        return frozenset(reached)
    raise AssertionError(op)

def model(node,text,mode):
    if mode=="full_match":
        return (0,len(text)) if len(text) in ends(node,text,0) else None
    for begin in (range(len(text)+1) if mode=="search" else (0,)):
        choices=ends(node,text,begin)
        if choices:return begin,max(choices)
    return None

def program():
    a=lit(97);b=lit(98)
    common=[b"",b"a",b"aa",b"ab",b"zaab",b"zzz",b"a\n",b"\n",b"\r",b"\x00",b"\xff",b".*"]
    cases=[
        (b"",EPS,common),(b"a",a,common),
        (b"a|aa",alt(a,seq(a,a)),common),
        (b"(ab|a)*b",seq(star(alt(seq(a,b),a)),b),common),
        (b"(a?)*",star(opt(a)),common),
        (b"(|a)*",star(alt(EPS,a)),common),
        (b"()",EPS,common),
        (b"^a+$",seq(BEGIN,plus(a),END),common),
        (b"a$",seq(a,END),common),
        (b"^$",seq(BEGIN,END),common),
        (b".",ANY,common),
        (b"\\.",lit(46),common),
        (b"\\*",lit(42),common),
        (b"\x00|\xff",alt(lit(0),lit(255)),common),
        (b"a?b+",seq(opt(a),plus(b)),common),
        (b"a"*63,seq(*([a]*63)),[b"a"*63,b"a"*64]),
        (b"a?"*16+b"a"*16,seq(*([opt(a)]*16+[a]*16)),[b"",b"a"*16,b"a"*32,b"a"*32+b"b"]),
        (b"(a|aa)*b",seq(star(alt(a,seq(a,a))),b),[b"a"*64,b"a"*63+b"b",b"b"]),
    ]
    bad=[
        (b"(","invalid_syntax",1),(b")","invalid_syntax",0),
        (b"a**","invalid_syntax",2),(b"a*?","invalid_syntax",2),
        (b"\\","invalid_syntax",0),(b"[a]","unsupported",0),
        (b"\\1","unsupported",1),(b"(?=a)","unsupported",1),
        (b"a{2}","unsupported",1),(b"\\d","unsupported",1),
        (b"a(","invalid_syntax",2),(b"a"*64,"budget_exhausted",64),
    ]
    lines=['#include "core_scalar_regex_unit.cpp"','int main(){',
           'if(scalar_regex_unit()!=0)return 90;',
           'cx::ScalarRegex re;cx::ByteBuffer pattern;cx::ByteBuffer input;',
           'cx::RegexCompileResult c;cx::RegexMatchResult m;int saved_states=0;']
    counts=Counter()
    def require(expr):
        lines.append(f'if(!({expr}))return 91;')
    def fill(name,data):
        lines.append(f'{name}.clear();')
        for x in data:require(f'{name}.try_append({x}u)')
    for pat,node,texts in cases:
        assert len(pat)<=64
        fill("pattern",pat)
        require('re.compile(pattern,c)==cx::RegexCompileStatus::ok&&c.status==cx::RegexCompileStatus::ok&&c.error_offset==-1&&re.ready()')
        require(f'c.bytes_examined=={len(pat)}&&c.states==re.state_count()&&c.states>0&&c.states<=64&&c.tokens<=c.bytes_examined')
        require('c.patch_edges>=0&&c.stack_peak>=0&&c.operator_steps>=0')
        counts["compiledPatterns"]+=1;counts["patternBytes"]+=len(pat)
        for text in texts:
            fill("input",text)
            for mode in ("full_match","prefix_match","search"):
                result=model(node,text,mode)
                counts["matchQueries"]+=1;counts[mode]+=1
                if result:
                    begin,end=result
                    require(f're.{mode}(input,m)==cx::RegexMatchStatus::matched&&m.matched()&&m.begin=={begin}&&m.end=={end}')
                    counts["matches"]+=1
                else:
                    require(f're.{mode}(input,m)==cx::RegexMatchStatus::no_match&&!m.matched()&&m.begin==-1&&m.end==-1')
                    counts["noMatches"]+=1
                require(f'm.program_checks==static_cast<unsigned int>(re.state_count())&&m.state_visits<=static_cast<unsigned int>((input.size()+1)*re.state_count())&&m.transition_checks<=static_cast<unsigned int>(input.size()*re.state_count())')
                require('m.epsilon_visits<=m.state_visits&&m.transition_matches<=m.transition_checks&&m.input_bytes<=static_cast<unsigned int>(input.size())&&m.work_steps<=re.match_budget_capacity()')
                require('m.work_steps>=m.program_checks+m.state_visits+m.transition_checks+m.input_bytes')
                require('m.work_steps<=static_cast<unsigned int>(re.state_count()+(input.size()+1)*(5*re.state_count()+1)+input.size())')
        # At least once per pattern true fresh budget refusal, not partial.
        fill("input",texts[-1])
        require('re.search(input,m,0u)==cx::RegexMatchStatus::budget_exceeded&&m.begin==-1&&m.end==-1&&m.work_steps==0u')
        counts["budgetRefusals"]+=1
    fill("pattern",b"a|aa")
    require('re.compile(pattern,c)==cx::RegexCompileStatus::ok')
    lines.append('saved_states=re.state_count();')
    fill("input",b"zaab")
    for pat,status,offset in bad:
        fill("pattern",pat)
        require(f're.compile(pattern,c)==cx::RegexCompileStatus::{status}&&c.status==cx::RegexCompileStatus::{status}&&c.error_offset=={offset}&&re.state_count()==saved_states')
        require('re.ready()&&re.search(input,m)==cx::RegexMatchStatus::matched&&m.begin==1&&m.end==3')
        counts["compileRefusals"]+=1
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
    with tempfile.TemporaryDirectory(prefix="s33-native-regex-",dir=args.work) as td:
        root=Path(td).resolve();source=root/"regex.cpp"
        generated,counts=program();source.write_text(generated);(receipts/"regex.cpp").write_text(generated)
        flags=["--backend=native","--target=linux","--compile-device=cpu","-std=c++23","-O0",
               "-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}","-I",str(support),"-I",str(tests)]
        observations=[]
        def invoke(label,command,status):
            trace=receipts/(label+".trace");start=time.monotonic_ns()
            run=subprocess.run([args.strace,"-f","-s","8192","-e","trace=execve,openat,connect","-o",str(trace),*map(str,command)],
                cwd=root,env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"},capture_output=True,text=True,timeout=240)
            (receipts/(label+".stdout")).write_text(run.stdout);(receipts/(label+".stderr")).write_text(run.stderr)
            rows=[r for r in trace.read_text().splitlines() if "execve(" in r and re.search(r"= 0$",r)]
            assert run.returncode==status,(label,run.returncode,run.stdout,run.stderr)
            assert len(rows)==1 and str(command[0]) in rows[0],rows
            observations.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-start,"exec":rows})
        obj=root/"regex.obj";deps=receipts/"regex.dependencies.json"
        invoke("compile",[cxc,*flags,f"--dependency-facts={deps}","-c",source,"-o",obj],0)
        dep=json.loads(deps.read_text());assert dep["accepted"] and dep["source"]==str(source)
        paths={row["path"] for row in dep["inputs"]}
        for h in ("scalar_regex.hpp","bounded_regex.hpp","regex_match.hpp","regex_storage.hpp","byte_buffer.hpp"):
            assert str(support/"cx/core"/h) in paths,(h,paths)
        assert obj.is_file() and obj.stat().st_size>0
        exe=root/"regex.exe";facts=receipts/"regex.link.json"
        invoke("link",[cxc,obj,"--backend=native","--compile-device=cpu","--linker=cxclinker",
            f"--sysroot={sdk/'sysroot'}","--link-facts",facts,"-o",exe],0)
        proof=json.loads(facts.read_text())["proof"]
        assert proof["accepted"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
        invoke("run",[exe],42)
        print(json.dumps({"unitCases":20,"modelChecks":counts,
            "verifiedSimpleWork":{"program_checks":2,"state_visits":2,"epsilon_visits":0,
                "transition_checks":1,"transition_matches":1,"input_bytes":1,"work_steps":8},
            "objectBytes":obj.stat().st_size,"imageBytes":exe.stat().st_size,
            "dependencyFacts":dep,"linkProof":proof,"observations":observations}))
if __name__=="__main__":main()

