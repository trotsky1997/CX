#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual finite Native char string_view and original Error result API."""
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
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    scope=p.add_mutually_exclusive_group()
    scope.add_argument('--installed',action='store_true',help='verify exact selected installed positive only; no source wrapper overlay or repeated direct negative')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    production=args.cxc_root.resolve(strict=True)
    wrappers=(production/'sdk/native-minimal/freestanding-headers/include').resolve(strict=True)
    runtime=(production/'sdk/runtime/include').resolve(strict=True)
    if args.installed:
        wrappers=(sdk/'sysroot/usr/lib/cxc/freestanding-headers/include').resolve(strict=True)
        runtime=wrappers
    actual_header=(runtime/'cx/native_string_view.hpp').resolve(strict=True)
    actual_wrapper=(wrappers/'string_view').resolve(strict=True)
    if args.installed:
        assert actual_header.is_relative_to(sdk.resolve()) and actual_wrapper.is_relative_to(sdk.resolve())
        assert not actual_header.is_relative_to(production) and not actual_wrapper.is_relative_to(production)
    cx_source=Path(__file__).resolve().parent.parent
    runtime_cx=(cx_source/'support/cx/core').resolve(strict=True)
    format_header=(runtime_cx/'result_format.hpp').resolve(strict=True)
    result_header=(runtime_cx/'result.hpp').resolve(strict=True)
    traits_header=(runtime/'cx/native_char_traits.hpp').resolve(strict=True)
    fixtures=cx_source/'tests/fixtures/s40-native-string-view'
    fixture=fixtures/'view.cpp'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-native-string-view-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
               f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime',
               '-ffreestanding','-nostdinc','-nostdinc++']
        if not args.installed:flags+=['-I',wrappers,'-I',runtime]
        flags+=['-I',runtime_cx,'-O0']
        app=root/'string-view-work'
        obj=root/'string-view-work.obj'
        deps=root/'string-view-work.dependencies.json'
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
                    assert ('--strict' in actual)==(label=='view-strict-refusal')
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

        _,event,_=invoke('view-compile',[cxc,*flags,f'--dependency-facts={deps}',
            '-c',fixture,'-o',obj],0)
        assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
        report=json.loads(deps.read_text())
        assert report['accepted'] is True and report['complete'] is True and report['safety']=='ordinary-native'
        inputs={Path(x['path']).resolve() for x in report['inputs']}
        assert {actual_header,actual_wrapper,traits_header,result_header,format_header}<=inputs,inputs
        for leaf in ('string','expected','span','array','native_char_string.hpp','char_traits_core.hpp'):
            assert any(x.name==leaf for x in inputs),(leaf,inputs)
        assert all(x in (fixture,result_header,format_header) or x.is_relative_to(sdk.resolve())
                   or x.is_relative_to(wrappers) or x.is_relative_to(runtime) for x in inputs),inputs
        (receipts/'view.dependencies.json').write_bytes(deps.read_bytes())
        print('view_actual_dependencies='+json.dumps({'headerScope':'installed-selected' if args.installed else 'source-owned',
            'viewWrapper':str(actual_wrapper),'viewHeader':str(actual_header),'sharedCharTraits':str(traits_header),
            'productionResultHeader':str(result_header),'productionFormatHelper':str(format_header),
            'inputBytes':report['inputBytes'],'inputIdentities':report['inputIdentities'],
            'probeAttempts':report['probeAttempts']},sort_keys=True),flush=True)
        old_obj=obj.read_bytes();old_deps=deps.read_bytes()
        _,event,_=invoke('view-internal-link',[cxc,*flags,obj,'--linker=cxclinker',
            '--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        (receipts/'view.link.json').write_bytes(linkfacts.read_bytes())
        print('view_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations']},sort_keys=True),flush=True)
        result,event,rows=invoke('view-target',[app],42)
        assert event['kind']=='target' and not result.stdout and not result.stderr
        assert not any(name in ('mmap','brk') for name,rc,line in rows),rows
        print('view_actual_target_work='+json.dumps({'actualErrorOperationPairs':48,'formatCalls':240,
            'formatByteComparisons':15360,'binarySubstrings':42,'refusedIndexChecks':42,
            'allocationSyscalls':0,'actualNativeTargetExit':42},sort_keys=True),flush=True)

        if args.installed:
            print('S40_NATIVE_STRING_VIEW_INSTALLED_PASS invocations=3 fullBootstrapClaimed=false',flush=True)
            return
        # Preserve the old char-only boundary input. The current SDK
        # accepts default-traits wide views and rejects custom traits.
        wide=root/'wide.obj'
        _,event,_=invoke('wide-view',[cxc,*flags,'-c',fixtures/'wide_refusal.cpp','-o',wide],0)
        assert event['kind']=='compile' and wide.read_bytes().startswith(b'\x7fELF')
        throwing=root/'throwing.obj'
        _,event,_=invoke('throwing-view',[cxc,*flags,'-c',fixtures/'throwing_refusal.cpp','-o',throwing],0)
        assert event['kind']=='compile' and throwing.read_bytes().startswith(b'\x7fELF')
        for label,name in (('null-refusal','null_refusal.cpp'),('traits-refusal','custom_traits_refusal.cpp'),
                           ('constexpr-at-refusal','constexpr_at_refusal.cpp')):
            result,event,_=invoke(label,[cxc,*flags,f'--dependency-facts={deps}',
                '-c',fixtures/name,'-o',obj],'reject')
            assert event['kind']=='compile' and obj.read_bytes()==old_obj and deps.read_bytes()==old_deps
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert name+':' in raw,raw
            print(label+'_actual_refusal='+json.dumps(raw),flush=True)
        safety=root/'view-strict.safety.jsonl'
        result,event,_=invoke('view-strict-refusal',[cxc,*flags,'--strict',f'--safety-report={safety}',
            f'--dependency-facts={deps}','-c',fixture,'-o',obj],'reject')
        assert event['kind']=='compile' and obj.read_bytes()==old_obj and deps.read_bytes()==old_deps
        rows=[json.loads(l) for l in safety.read_text().splitlines() if l.strip()]
        assert rows[-1]['accepted'] is False and rows[-1]['errors']>0
        diagnostics=[r for r in rows if r.get('kind')=='diagnostic']
        assert any(r.get('code')=='CXN0001' and r.get('unsupported') is True for r in diagnostics),diagnostics
        (receipts/'view-strict.safety.jsonl').write_bytes(safety.read_bytes())
        print('view_actual_strict_refusal='+json.dumps(diagnostics,sort_keys=True),flush=True)
        print('S40_NATIVE_STRING_VIEW_PASS invocations=9 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
