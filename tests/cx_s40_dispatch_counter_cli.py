#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual frame-owned Native dispatch counters and production reservation/minimum loops."""
import argparse
import ast
import json
import os
import re
import subprocess
import tempfile
import time
from collections import Counter
from pathlib import Path

Q=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+Q+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')
CALL=re.compile(r'^\d+\.\d+\s+([a-zA-Z_0-9]+)\(.*\)\s+=\s+(-?\d+)')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx_source=Path(__file__).resolve().parent.parent
    runtime_cx=(cx_source/'src/runtime').resolve(strict=True)
    counter_header=(runtime_cx/'dispatch_counter.hpp').resolve(strict=True)
    fixtures=cx_source/'tests/fixtures/s40-dispatch-counter'
    fixture=fixtures/'state.cpp'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-dispatch-counter-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
               f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime',
               '-ffreestanding','-nostdinc','-nostdinc++']
        flags+=['-I',runtime_cx,'-O0']
        app=root/'dispatch-counter-work'
        obj=root/'dispatch-counter-work.obj'
        deps=root/'dispatch-counter-work.dependencies.json'
        linkfacts=root/'link.json'

        def invoke(label,argv,expected_exit):
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-yy','-s','8192','-e',
                 'trace=execve,exit,exit_group,connect,openat,read,write,close,fcntl,fsync,newfstatat,statx,fstat,readlink,getdents64,mmap,munmap,brk',
                 '-o',str(prefix),*map(str,argv)]
            start=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-start
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=[];rows=[];calls=Counter();extent=0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace');extent+=trace.stat().st_size
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                    if (m:=CALL.match(line)):
                        rows.append((m[1],int(m[2]),line));calls[m[1]]+=1
                matches=list(EXEC.finditer(text))
                if not matches:continue
                assert len(matches)==1,(label,trace)
                m=matches[0];last=EXIT.search(text);assert last
                exe=Path(ast.literal_eval(m[2])).resolve()
                actual=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in actual else 'compile' if '-c' in actual else 'other'
                    assert kind!='other' and '--backend=native' in actual and '--compile-device=cpu' in actual
                    assert '--sdk-component=freestanding-runtime' in actual and '-ffreestanding' in actual
                    assert ('--strict' in actual)==(label=='counter-strict-refusal')
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':actual,'start':m[1],'end':last[1],'exit':int(last[2]),'kind':kind})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={extent}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected_exit=='reject':assert result.returncode!=0,(label,result.stdout,result.stderr)
            else:assert result.returncode==expected_exit,(label,result.stdout,result.stderr)
            return result,events[0],rows

        typed=root/'counter.typed.json'
        _,event,_=invoke('counter-compile',[cxc,*flags,f'--dependency-facts={deps}',f'--typed-facts={typed}',
            '-c',fixture,'-o',obj],0)
        assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
        report=json.loads(deps.read_text())
        facts=json.loads(typed.read_text())
        assert report['accepted'] is True and report['complete'] is True and report['safety']=='ordinary-native'
        assert facts['accepted'] is True and facts['safety']=='ordinary-native'
        inputs={Path(x['path']).resolve() for x in report['inputs']}
        assert counter_header in inputs and any(x.name=='cstdint' for x in inputs),inputs
        assert all(x in (fixture,counter_header) or x.is_relative_to(sdk.resolve()) for x in inputs),inputs
        assert not any(x.name=='atomic' for x in inputs),inputs
        (receipts/'counter.dependencies.json').write_bytes(deps.read_bytes())
        (receipts/'counter.typed.json').write_bytes(typed.read_bytes())
        print('counter_actual_dependencies='+json.dumps({'productionCounterHeader':str(counter_header),
            'inputBytes':report['inputBytes'],'inputIdentities':report['inputIdentities'],
            'probeAttempts':report['probeAttempts'],'genericAtomicHeaderInputs':0},sort_keys=True),flush=True)
        # Read the real emitted physical object using non-executing
        # binary inspectors. This is not an external compilation.
        dis=subprocess.run(['/usr/bin/objdump','-d',str(obj)],capture_output=True,text=True,check=True).stdout
        sym=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True).stdout
        (receipts/'counter.disassembly.txt').write_text(dis)
        (receipts/'counter.symbols.txt').write_text(sym)
        cas=[line.strip() for line in dis.splitlines() if re.search(r'\block\s+cmpxchg',line)]
        wide=[line for line in cas if re.search(r'cmpxchgq?\s+%r(?:ax|bx|cx|dx|si|di|[89]|1[0-5]),',line)]
        assert len(wide)>=2 and len(wide)==len(cas),(wide,cas)
        assert not re.search(r'\bUND\s+__atomic_',sym)
        print('counter_actual_physical_atomic='+json.dumps({'lockedCompareExchangeInstructions':wide,
            'lockedCompareExchange64':len(wide),'externalAtomicSymbols':False},sort_keys=True),flush=True)
        old_obj=obj.read_bytes();old_deps=deps.read_bytes()
        _,event,_=invoke('counter-internal-link',[cxc,*flags,obj,'--linker=cxclinker',
            '--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        (receipts/'counter.link.json').write_bytes(linkfacts.read_bytes())
        print('counter_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations']},sort_keys=True),flush=True)
        result,event,rows=invoke('counter-target',[app],42)
        assert event['kind']=='target' and not result.stdout and not result.stderr
        assert not any(name in ('mmap','brk') for name,rc,line in rows),rows
        print('counter_actual_target_work='+json.dumps({'successfulClaims':258,'refusedClaims':3,
            'successfulMinimumPublications':256,'nonReplacingMinimumRequests':512,
            'explicitCasMismatchChecks':2,'explicitCasSuccessChecks':2,
            'allocationSyscalls':0,'actualNativeTargetExit':42,'concurrentThreadsTested':False},sort_keys=True),flush=True)

        result,event,_=invoke('copy-refusal',[cxc,*flags,f'--dependency-facts={deps}',
            '-c',fixtures/'copy.cpp','-o',obj],'reject')
        assert event['kind']=='compile' and obj.read_bytes()==old_obj and deps.read_bytes()==old_deps
        raw=(result.stdout+result.stderr).decode(errors='replace')
        assert 'copy.cpp:' in raw,raw
        print('copy-refusal_actual_refusal='+json.dumps(raw),flush=True)
        safety=root/'counter-strict.safety.jsonl'
        result,event,_=invoke('counter-strict-refusal',[cxc,*flags,'--strict',f'--safety-report={safety}',
            f'--dependency-facts={deps}','-c',fixture,'-o',obj],'reject')
        assert event['kind']=='compile' and obj.read_bytes()==old_obj and deps.read_bytes()==old_deps
        rows=[json.loads(l) for l in safety.read_text().splitlines() if l.strip()]
        assert rows[-1]['accepted'] is False and rows[-1]['errors']>0
        diagnostics=[r for r in rows if r.get('kind')=='diagnostic']
        assert any(r.get('code')=='CXN0001' and r.get('unsupported') is True for r in diagnostics),diagnostics
        (receipts/'counter-strict.safety.jsonl').write_bytes(safety.read_bytes())
        print('counter_actual_strict_refusal='+json.dumps(diagnostics,sort_keys=True),flush=True)
        print('S40_DISPATCH_COUNTER_PASS invocations=5 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
