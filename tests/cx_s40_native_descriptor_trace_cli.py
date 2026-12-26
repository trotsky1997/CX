#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual bounded selected system descriptor work; not full self-bootstrap."""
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
    cxc=args.cxc.resolve(strict=True)
    sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s40-native-descriptor-trace/descriptor_work.cpp'
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-descriptor-trace-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23',
               '-nostdinc','-nostdinc++',f'--sysroot={sdk/"sysroot"}',
               '--sdk-component=system','-O0']
        app=root/'descriptor-work'
        obj=root/'descriptor-work.obj'
        dependencies=root/'dependencies.json'
        linkfacts=root/'link.json'

        def invoke(label,argv,expected):
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-yy','-s','8192','-e',
                'trace=execve,exit,exit_group,connect,openat,read,write,newfstatat,statx,fstat,readlink,getdents64,mmap,munmap,brk,fcntl,dup2,close',
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            rows=[]; counter=Counter(); total=0; events=[]
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                    if (m:=CALL.match(line)):
                        name,rc=m[1],int(m[2]);counter[name]+=1
                        rows.append((name,rc,line))
                launches=list(EXEC.finditer(text))
                if not launches:continue
                assert len(launches)==1,(label,trace)
                start=launches[0]; end=EXIT.search(text)
                assert end,(label,trace)
                exe=Path(ast.literal_eval(start[2])).resolve()
                actual_argv=[ast.literal_eval(x) for x in re.findall(Q,start[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in actual_argv else 'compile' if '-c' in actual_argv else 'query'
                    assert kind!='query' and '--backend=native' in actual_argv and '--compile-device=cpu' in actual_argv
                    assert '--sdk-component=system' in actual_argv
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':actual_argv,'start':start[1],'end':end[1],
                    'exit':int(end[2]),'kind':kind,'pid':trace.name.rsplit('.',1)[-1]})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' calls={json.dumps(dict(counter),sort_keys=True)} trace_bytes={total}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            assert result.returncode==expected,(label,result.stdout,result.stderr)
            return events[0],rows

        event,_=invoke('descriptor-compile',[cxc,*flags,f'--dependency-facts={dependencies}',
            '-c',fixture,'-o',obj],0)
        assert event['kind']=='compile' and '--strict' not in event['argv']
        assert obj.read_bytes().startswith(b'\x7fELF')
        deps=json.loads(dependencies.read_text())
        assert deps['schema']=='cxc.native-tu-dependencies.v1' and deps['accepted'] is True and deps['complete'] is True
        header=[x for x in deps['inputs'] if Path(x['path']).parts[-2:]==('cxc','system.h')]
        assert len(header)==1 and Path(header[0]['path']).resolve().is_relative_to(sdk.resolve())
        print('descriptor_actual_dependency='+json.dumps({'header':header[0],
            'inputBytes':deps['inputBytes'],'inputIdentities':deps['inputIdentities'],'probeAttempts':deps['probeAttempts']},sort_keys=True),flush=True)

        event,_=invoke('descriptor-internal-link',[cxc,*flags,obj,'--linker=cxclinker',
            '--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedImage'] is True and link['validatedInputs'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        assert link['sdkSystemMembersDecoded']==1 and link['sdkSystemMembersSelected']==1
        archive=Path(link['sdkSystemArchive']).resolve(strict=True)
        assert archive.is_relative_to(sdk.resolve())
        print('descriptor_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,
            'executableBytes':app.stat().st_size,'linkObjects':link['objects'],'relocations':link['relocations'],
            'systemArchive':str(archive),'systemArchiveBytes':archive.stat().st_size,
            'systemMembersDecoded':link['sdkSystemMembersDecoded'],'systemMembersSelected':link['sdkSystemMembersSelected']},sort_keys=True),flush=True)

        event,rows=invoke('descriptor-run',[app],42)
        assert event['kind']=='target'
        duplicate=[r for r in rows if r[0]=='fcntl' and 'F_DUPFD_CLOEXEC' in r[2]]
        flags=[r for r in rows if r[0]=='fcntl' and 'F_GETFD' in r[2]]
        replacements=[r for r in rows if r[0]=='dup2']
        reads=[r for r in rows if r[0]=='read']
        writes=[r for r in rows if r[0]=='write']
        closes=[r for r in rows if r[0]=='close']
        assert len([r for r in duplicate if r[1]>=3])==16
        assert len([r for r in flags if r[1]>=0])==80
        assert len([r for r in replacements if r[1]>=0])==32
        assert len([r for r in replacements if r[1]==-1 and 'EBADF' in r[2]])==16
        assert len([r for r in writes if r[1]==1])==96 and sum(max(0,r[1]) for r in writes)==96
        assert len([r for r in reads if r[1]>0])==32 and sum(max(0,r[1]) for r in reads)==96
        assert len([r for r in reads if r[1]==0])==32
        assert len([r for r in closes if r[1]==0])==81,closes
        # Independent physical leaf contents, read only after actual target accepted.
        total=0
        for i in range(16):
            tag=16+i
            left=(root/f'source{i:02d}').read_bytes()
            right=(root/f'destination{i:02d}').read_bytes()
            assert left==bytes((tag,tag+1,tag+2,tag+3))
            assert right==bytes((tag+10,tag+11))
            total+=len(left)+len(right)
        assert total==96
        print('descriptor_actual_target_work='+json.dumps({'duplicateCalls':len(duplicate),
            'flagCalls':len(flags),'replacementCalls':len(replacements),
            'replacementAccepted':sum(r[1]>=0 for r in replacements),
            'replacementEBADF':sum(r[1]==-1 and 'EBADF' in r[2] for r in replacements),
            'readCalls':len(reads),'readBytes':sum(max(0,r[1]) for r in reads),
            'writeCalls':len(writes),'writeBytes':sum(max(0,r[1]) for r in writes),
            'closeCalls':len(closes),'verifiedOwnedFiles':32,'verifiedFileBytes':total},sort_keys=True),flush=True)
        print('S40_SELECTED_DESCRIPTOR_TRACE_PASS invocations=3 fullBootstrapClaimed=false ordinaryNativeOnly=true',flush=True)


if __name__=='__main__':
    main()
