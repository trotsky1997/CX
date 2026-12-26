#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected packaged Native OutputStream + independent borrowed file workload."""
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


def expected(second):
    rows=[]
    for i in range(16):
        signed=-9223372036854775808+i if second else -i
        unsigned=18446744073709551615-i if second else 4294967280+i
        flag=int(i%2!=0) if second else int(i%2==0)
        rows.append(('{"row":'+str(i)+',"signed":'+str(signed)+',"unsigned":'+str(unsigned)+
                     ',"flag":'+str(flag)+',"kind":"native"}\n').encode('ascii'))
    return b''.join(rows)+b'X\0Y\n'+(b'owner-B\n' if second else b'owner-A\n')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s40-native-output-trace/output_work.cpp'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-native-output-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
               f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime',
               '-ffreestanding','-fno-exceptions','-nostdinc','-nostdinc++','-O0']
        app=root/'output-work'
        obj=root/'output-work.obj'
        deps=root/'output-work.dependencies.json'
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
                    assert '--strict' not in actual
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':actual,'start':m[1],'end':last[1],'exit':int(last[2]),'kind':kind})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={extent}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            assert result.returncode==expected_exit,(label,result.stdout,result.stderr)
            return result,events[0],rows

        _,event,_=invoke('output-user-compile',[cxc,*flags,f'--dependency-facts={deps}',
            '-c',fixture,'-o',obj],0)
        assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
        report=json.loads(deps.read_text())
        assert report['accepted'] is True and report['complete'] is True and report['safety']=='ordinary-native'
        inputs={Path(x['path']).resolve() for x in report['inputs']}
        headers=[x for x in inputs if x.is_relative_to(sdk.resolve()) and x.parts[-2:]==('cx','native_output.hpp')]
        assert len(headers)==1 and any(x.is_relative_to(sdk.resolve()) and x.name=='cstdio' for x in inputs)
        assert all(x==fixture or x.is_relative_to(sdk.resolve()) for x in inputs),inputs
        print('output_actual_dependency='+json.dumps({'selectedOutputHeader':str(headers[0]),'inputBytes':report['inputBytes'],
            'inputIdentities':report['inputIdentities'],'probeAttempts':report['probeAttempts']},sort_keys=True),flush=True)

        _,event,_=invoke('output-internal-link',[cxc,*flags,obj,'--linker=cxclinker',
            '--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        archive=Path(link['sdkStdioArchive']).resolve(strict=True)
        assert archive.is_relative_to(sdk.resolve())
        assert link['sdkStdioMembersDecoded']>=link['sdkStdioMembersSelected']>0
        output_archive=Path(link['sdkOutputArchive']).resolve(strict=True)
        assert output_archive.is_relative_to(sdk.resolve())
        assert link['sdkOutputMembersDecoded']==1 and link['sdkOutputMembersSelected']==1
        print('output_actual_physical='+json.dumps({'userObjectBytes':obj.stat().st_size,
            'outputArchive':str(output_archive),'outputArchiveBytes':output_archive.stat().st_size,
            'outputMembersDecoded':link['sdkOutputMembersDecoded'],'outputMembersSelected':link['sdkOutputMembersSelected'],
            'executableBytes':app.stat().st_size,'linkObjects':link['objects'],'relocations':link['relocations'],
            'stdioArchive':str(archive),'stdioArchiveBytes':archive.stat().st_size,
            'stdioMembersDecoded':link['sdkStdioMembersDecoded'],'stdioMembersSelected':link['sdkStdioMembersSelected']},sort_keys=True),flush=True)

        result,event,rows=invoke('output-target',[app],42)
        assert event['kind']=='target' and not result.stdout and not result.stderr
        written=Counter();successful_writes=Counter();closed=Counter();opened=Counter()
        for kind,rc,line in rows:
            if kind=='write' and rc>0:
                for leaf in ('output-a.bin','output-b.bin'):
                    if leaf+'>' in line:written[leaf]+=rc;successful_writes[leaf]+=1;break
                else:raise AssertionError(('unrelated successful write',line))
            if kind=='close' and rc==0:
                for leaf in ('output-a.bin','output-b.bin'):
                    if leaf+'>' in line:closed[leaf]+=1
            if kind=='openat' and rc>=0:
                for leaf in ('output-a.bin','output-b.bin'):
                    if '"'+leaf+'"' in line:
                        assert 'O_EXCL' in line
                        opened[leaf]+=1
        exact={}
        for second,leaf in ((False,'output-a.bin'),(True,'output-b.bin')):
            actual=(root/leaf).read_bytes();want=expected(second)
            assert actual==want,(leaf,len(actual),len(want))
            assert written[leaf]==len(want) and successful_writes[leaf]==162 and closed[leaf]==1 and opened[leaf]==1, (leaf,written,successful_writes,closed,opened)
            (receipts/leaf).write_bytes(actual)
            exact[leaf]={'records':16,'fileBytes':len(actual),'successfulWriteBytes':written[leaf],
                         'successfulWrites':successful_writes[leaf],'ownedCloseCalls':closed[leaf]}
        print('output_actual_target_work='+json.dumps({'files':exact,'records':32,'verifiedBytes':sum(written.values()),
             'writeCalls':sum(successful_writes.values()),'actualPackagedOutputMemberSelected':True},sort_keys=True),flush=True)
        print('S40_NATIVE_OUTPUT_TRACE_PASS invocations=3 selectedPackagedProvider=true fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
