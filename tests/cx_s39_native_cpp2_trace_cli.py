#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual Native Cpp2 typed closure and process trace."""
import argparse
import ast
import json
import os
import re
import struct
import subprocess
import tempfile
import time
from collections import Counter
from pathlib import Path

STRING=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+STRING+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def elf_functions(path):
    """Read actual ELF64 little-endian section/symbol tables, not source guesses."""
    data=path.read_bytes()
    assert data[:6]==b'\x7fELF\x02\x01'
    header=struct.unpack_from('<16sHHIQQQIHHHHHH',data)
    assert header[1]==1 and header[2]==62
    shoff,shentsize,shnum=header[6],header[11],header[12]
    assert shentsize==64 and shoff+shentsize*shnum<=len(data)
    sections=[struct.unpack_from('<IIQQQQIIQQ',data,shoff+i*64) for i in range(shnum)]
    symbols=[]
    for row in sections:
        if row[1]!=2:
            continue
        offset,size,link,entry=row[4],row[5],row[6],row[9]
        assert entry==24 and size%entry==0 and offset+size<=len(data)
        strings=sections[link]
        table=data[strings[4]:strings[4]+strings[5]]
        for p in range(offset,offset+size,entry):
            name,info,other,section,value,extent=struct.unpack_from('<IBBHQQ',data,p)
            if info&15==2 and section!=0:
                end=table.index(b'\0',name)
                symbols.append((table[name:end].decode('ascii'),extent))
    assert symbols and all(size>0 for _,size in symbols)
    return symbols


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True)
    sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s39-cpp2-trace'
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s39-cpp2-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-O0']
        app=root/'strict-work'
        invocations=0

        def invoke(label,argv,expected):
            nonlocal invocations
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-s','8192','-e',
                 'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk',
                 '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            invocations+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=[]; calls=Counter(); total=0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                content=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                calls.update({name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',content))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')})
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',content)
                for line in content.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line),(label,line)
                matches=list(EXEC.finditer(content))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace)
                m=matches[0]; last=EXIT.search(content)
                assert last,(label,trace)
                exe=Path(ast.literal_eval(m[2])).resolve()
                actual_argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in actual_argv else 'compile' if '-c' in actual_argv else 'query'
                    assert kind!='query' and '--backend=native' in actual_argv and '--compile-device=cpu' in actual_argv
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':actual_argv,'start':m[1],'end':last[1],
                    'exit':int(last[2]),'kind':kind,'pid':trace.name.rsplit('.',1)[-1]})
            assert len(events)==1,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={total}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0 and events[0]['kind']=='compile',(label,result)
            else:
                assert result.returncode==expected,(label,result.stdout,result.stderr)
            assert events[0]['exit']==result.returncode
            return result,events[0]

        source=fixture/'strict_work.cpp2'
        obj=root/'strict-work.o'
        safety=root/'strict-work.safety.jsonl'
        facts=root/'strict-work.cpp2.json'
        result,event=invoke('strict-cpp2-compile',[cxc,*flags,'--strict',
            f'--safety-report={safety}',f'--cpp2-facts={facts}','-c',source,'-o',obj],0)
        assert event['kind']=='compile' and str(source) in event['argv']
        report=json.loads(facts.read_text())
        assert report['schema']=='cxc.native-cpp2.v1' and report['accepted'] is True
        assert Path(report['source']).resolve()==source.resolve()
        assert report['sourceBytes']==source.stat().st_size
        assert report['scope']=='native-cpp2-scalar-v1' and report['strict'] is True
        assert report['functions']==33 and report['parameters']==32
        assert report['generatedBytes']>0 and report['tokens']>0 and report['statements']>=257
        assert report['exactMappedTokens']>0 and report['syntheticTokens']>0
        assert report['mapSegments']>0 and report['mappedCopiedBytes']>0
        assert report['mappedAnchoredBytes']>0 and report['unmappedBytes']>=0
        print('strict_actual_cpp2='+json.dumps(report,sort_keys=True),flush=True)
        rows=[json.loads(line) for line in safety.read_text().splitlines() if line.strip()]
        policy,summary=rows[0],rows[-1]
        assert policy['frontend']=='CXCfronted' and policy['backend']=='native'
        assert summary['accepted'] is True and summary['errors']==0 and summary['unsafe']==0
        assert summary['objectBytes']==obj.stat().st_size
        assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
        assert summary['sourceFunctionsChecked']==33 and summary['selectedCallChecks']>=64
        print('strict_actual_safety='+json.dumps({'policy':policy,'summary':summary},sort_keys=True),flush=True)
        symbols=elf_functions(obj)
        assert len(symbols)==33 and any(name=='main' for name,_ in symbols),symbols
        print('strict_actual_functions='+json.dumps(symbols),flush=True)
        linkfacts=root/'strict-work.link.json'
        _,event=invoke('strict-cpp2-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        _,event=invoke('strict-cpp2-run',[app],42)
        assert event['kind']=='target'
        print('strict_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
             'linkObjects':link['objects'],'relocations':link['relocations'],'definedFunctions':len(symbols)},sort_keys=True),flush=True)
        previous=obj.read_bytes()
        previous_facts=facts.read_bytes()
        # Actual authored simple source exceeds only the producer's function cap.
        refused=fixture/'function_budget.cpp2'
        negative=root/'function-budget.safety.jsonl'
        result,event=invoke('cpp2-function-budget-refusal',[cxc,*flags,'--strict',
            f'--safety-report={negative}',f'--cpp2-facts={facts}','-c',refused,'-o',obj],'reject')
        assert event['kind']=='compile'
        raw=(result.stdout+result.stderr).decode(errors='replace')
        assert re.search(r'function_budget\.cpp2:257:1:',raw),raw
        assert 'Cpp2 function budget exceeded' in raw,raw
        assert obj.read_bytes()==previous and facts.read_bytes()==previous_facts
        print('cpp2_budget_actual_refusal='+json.dumps({'source':str(refused),
              'line':257,'column':1,'sourceDefinitions':257,
              'message':'Cpp2 function budget exceeded','previousObjectPreserved':True,
              'previousFactsPreserved':True}),flush=True)
        print(f'S39_CPP2_TRACE_PASS invocations={invocations}',flush=True)


if __name__=='__main__':
    main()
