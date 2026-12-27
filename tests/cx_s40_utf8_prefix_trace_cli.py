#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual production RFC3629 UTF-8 prefix length, Native Strict direct four-byte views."""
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


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True,help='actual current CXC production source tree')
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    production=args.cxc_root.resolve(strict=True)/'dev/src'
    actual_header=(production/'support/utf8_prefix_length.h').resolve(strict=True)
    fixture=Path(__file__).resolve().parent/'fixtures/s40-utf8-prefix-trace'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-utf8-prefix-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-I',production,'-O0']
        app=root/'utf8-prefix'
        obj=root/'utf8-prefix.o'
        proof=root/'utf8-prefix.safety.jsonl'
        deps=root/'utf8-prefix.dependencies.json'

        def invoke(label,argv,expected):
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-s','8192','-e',
                 'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk',
                 '-o',str(prefix),*map(str,argv)]
            start=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-start
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=[];calls=Counter();extent=0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace');extent+=trace.stat().st_size
                calls.update({name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                     for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')})
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                matches=list(EXEC.finditer(text))
                if not matches:continue
                assert len(matches)==1,(label,trace)
                m=matches[0];last=EXIT.search(text);assert last
                exe=Path(ast.literal_eval(m[2])).resolve()
                av=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in av else 'compile' if '-c' in av else 'other'
                    assert kind!='other' and '--backend=native' in av and '--compile-device=cpu' in av
                    if kind=='compile':assert '--strict' in av
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':av,'start':m[1],'end':last[1],'exit':int(last[2]),'kind':kind})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={extent}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':assert result.returncode!=0 and events[0]['kind']=='compile'
            else:assert result.returncode==expected,(label,result.stdout,result.stderr)
            return result,events[0]

        _,event=invoke('utf8-prefix-compile',[cxc,*flags,'--strict',f'--safety-report={proof}',
            f'--dependency-facts={deps}','-c',fixture/'utf8_boundaries.cpp','-o',obj],0)
        assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
        rows=[json.loads(l) for l in proof.read_text().splitlines() if l.strip()]
        policy,summary=rows[0],rows[-1]
        assert policy['frontend']=='CXCfronted' and policy['backend']=='native' and policy['fullStrict'] is False
        assert summary['accepted'] is True and summary['unsafe']==0 and summary['errors']==0
        assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
        assert summary['arrayViewParameterChecks']==1 and summary['arrayViewArgumentChecks']==32
        assert summary['arrayViewReadChecks']==4 and summary['arrayViewLowirReads']==4
        assert summary['arrayViewLowirCalls']==32 and summary['arrayViewOwnerCells']==128
        assert summary['arrayPhysicalRegions']==128 and summary['arrayReadChecks']==128
        assert summary['sourceFunctionsChecked']>=2 and summary['selectedCallChecks']>=32
        assert summary['objectBytes']==obj.stat().st_size
        print('utf8_prefix_actual_safety='+json.dumps({'policy':policy,'summary':summary},sort_keys=True),flush=True)
        recorded=json.loads(deps.read_text())
        assert recorded['accepted'] is True and recorded['complete'] is True
        assert recorded['schema']=='cxc.native-tu-dependencies.v1'
        paths={Path(u['path']).resolve() for u in recorded['inputs']}
        assert actual_header in paths,paths
        print('utf8_prefix_actual_dependencies='+json.dumps({'productionHeader':str(actual_header),
             'inputBytes':recorded['inputBytes'],'inputIdentities':recorded['inputIdentities'],
             'probeAttempts':recorded['probeAttempts']},sort_keys=True),flush=True)
        old_bytes=obj.read_bytes();old_deps=deps.read_bytes()
        linked=root/'utf8-prefix.link.json'
        _,event=invoke('utf8-prefix-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linked,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linked.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        _,event=invoke('utf8-prefix-target',[app],42)
        assert event['kind']=='target'
        print('utf8_prefix_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations'],'prefixCases':32,'acceptedPrefixes':14,'refusedPrefixes':18,'localOwnerCells':128},sort_keys=True),flush=True)

        neg=root/'nonlocal-owner.safety.jsonl'
        result,event=invoke('nonlocal-owner-refusal',[cxc,*flags,'--strict',f'--safety-report={neg}',
            f'--dependency-facts={deps}','-c',fixture/'nonlocal_owner.cpp','-o',obj],'reject')
        assert event['kind']=='compile' and obj.read_bytes()==old_bytes and deps.read_bytes()==old_deps
        raw=(result.stdout+result.stderr).decode(errors='replace')
        assert 'nonlocal_owner.cpp:' in raw,raw
        diagnostics=[json.loads(l) for l in neg.read_text().splitlines() if l.strip()]
        assert diagnostics[-1]['accepted'] is False and diagnostics[-1]['errors']>0
        actual=[x for x in diagnostics if x['kind']=='diagnostic']
        assert any(Path(x['file']).name=='nonlocal_owner.cpp' and x['line'] in (3,5) and x['code']=='CXN0001' and x['unsupported'] is True for x in actual),actual
        print('nonlocal_owner_actual_refusal='+json.dumps(actual,sort_keys=True),flush=True)
        print('S40_UTF8_PREFIX_TRACE_PASS invocations=4 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
