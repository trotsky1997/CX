#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual Native loopback HTTP, bounded event queue and cancellation trace."""
import argparse
import ast
import json
import os
import re
import subprocess
import tempfile
import time
from collections import Counter
from decimal import Decimal
from pathlib import Path

STRING=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+STRING+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXECAT=re.compile(r'(?m)^(\d+\.\d+)\s+execveat\(\d+<([^>]+)>, "", \[(.*?)\],.*\)\s+=\s+0$')
SIGNAL_EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ killed by (SIG[A-Z0-9]+)(?: \(core dumped\))? \+\+\+$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--support',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True)
    support=args.support.resolve(strict=True)
    fixture=Path(__file__).resolve().parent/'fixtures/s36-event-http'
    sdk=cxc.parent.parent
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s36-event-http-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={'PATH':'/usr/bin:/bin','HOME':str(root),'NO_COLOR':'1','LC_ALL':'C'}
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','--sdk-component=network','-I',support,'-I',root,'-O0']
        targets=set()
        actual_syscalls=('connect','socket','openat','read','write','close','newfstatat','fstat','statx','readlink','getdents64','mmap','munmap','brk','rename','renameat','renameat2','unlink','unlinkat','fsync','fdatasync','pipe','pipe2','dup2','dup3','fcntl','clone','clone3','fork','vfork','wait4','waitid','execve','execveat','poll','ppoll','kill','clock_gettime','bind','listen','getsockname','getpeername','getsockopt','setsockopt','accept','accept4','sendto','recvfrom','sendmsg','recvmsg','shutdown','eventfd','eventfd2')

        def audit(prefix,label):
            events,file_calls,total=[],Counter(),0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                for entry in text.splitlines():
                    if re.search(r'\b(?:connect|bind)\(',entry):
                        assert label=='event-http-run' and 'sa_family=AF_INET' in entry and '127.0.0.1' in entry,(label,entry)
                    if re.search(r'\bsocket\(',entry):
                        assert label=='event-http-run' and 'socket(AF_INET,' in entry,(label,entry)
                file_calls.update({name:len(re.findall(r'\b'+name+r'\(',text)) for name in actual_syscalls})
                for line in text.splitlines():
                    if re.search(r'\b(?:openat|newfstatat|statx|readlink)\(',line):
                        # No undeclared host C++ standard library fallback.
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line),(label,line)
                matches=[(m,False) for m in EXEC.finditer(text)]+[(m,True) for m in EXECAT.finditer(text)]
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name,matches)
                m,fd_exec=matches[0]
                last=EXIT.search(text)
                signaled=SIGNAL_EXIT.search(text)
                assert last or signaled,(label,trace.name)
                path=Path(m[2] if fd_exec else ast.literal_eval(m[2]))
                exe=(path if path.is_absolute() else root/path).resolve()
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in argv else 'compile' if '-c' in argv else 'query'
                    if kind!='query':
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv and '--sdk-component=network' in argv
                    else:
                        assert argv[1:3]==['sdk','inspect']
                else:
                    assert exe in targets,(label,exe)
                    kind='target'
                event={'exe':str(exe),'argv':argv,'start':m[1],'end':(last or signaled)[1],
                       'exit':int(last[2]) if last else None,'signal':signaled[2] if signaled else None,
                       'kind':kind,'pid':trace.name.rsplit('.',1)[-1],'execveat':fd_exec}
                assert Decimal(event['end'])>=Decimal(event['start'])
                events.append(event)
            assert events,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(file_calls),sort_keys=True)} trace_bytes={total}',flush=True)
            return sorted(events,key=lambda e:Decimal(e['start']))

        def invoke(label,argv,expected):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            call=[args.strace,'-ff','-ttt','-yy','-s','8192','-e',
                'trace=exit,exit_group,'+','.join(actual_syscalls),
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0 and len(events)==1 and events[0]['kind']=='compile',(label,result)
            else:
                assert result.returncode==expected,(label,argv,result.stdout,result.stderr)
            return result,events

        query,events=invoke('network-inspect',[cxc,'sdk','inspect','--root',sdk,'--target','linux-x64','--component','network','--json'],0)
        assert len(events)==1 and events[0]['kind']=='query'
        discovery=json.loads(query.stdout)
        assert discovery['accepted'] is True and discovery['frontend']=='CXCfronted'
        assert discovery['selectedComponents']==['core','network']
        component=discovery['components']['network']
        assert component['kind']=='native-loopback-runtime' and component['archiveMembers']==1
        archive=Path(component['archive'])
        assert archive.is_relative_to(sdk) and archive.is_file() and component['archiveBytes']==archive.stat().st_size
        assert discovery['work']['networkHeaderFiles']==1 and discovery['work']['networkHeaderBytes']==0
        assert discovery['work']['networkArchiveBytes']==archive.stat().st_size and discovery['work']['networkArchiveMembers']==1
        print('network_actual_discovery='+json.dumps(discovery,sort_keys=True),flush=True)

        obj=root/'event-http.obj'
        _,events=invoke('event-http-compile',[cxc,*flags,'-c',fixture/'ordinary_event_http.cpp','-o',obj],0)
        assert len(events)==1 and events[0]['kind']=='compile' and '--strict' not in events[0]['argv']
        assert obj.read_bytes().startswith(b'\x7fELF')
        app=root/'event-http'
        link_file=root/'event-http.link.json'
        _,events=invoke('event-http-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',link_file,'-o',app],0)
        proof=json.loads(link_file.read_text())['proof']
        assert len(events)==1 and events[0]['kind']=='link'
        assert proof['accepted'] is True and proof['validatedInputs'] is True and proof['validatedImage'] is True
        assert proof['linker']=='cxclinker' and proof['executableBytes']==app.stat().st_size and app.read_bytes().startswith(b'\x7fELF')
        assert proof['sdkNetworkArchive']==str(archive)
        assert proof['sdkNetworkMembersDecoded']==proof['sdkNetworkMembersSelected']==1
        print('event-http_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,'link':proof},sort_keys=True),flush=True)
        targets.add(app)

        _,events=invoke('event-http-run',[app],42)
        assert len(events)==1 and events[0]['kind']=='target' and events[0]['exit']==42
        trace=(receipts/f"event-http-run.trace.{events[0]['pid']}").read_text(errors='replace')
        lines=trace.splitlines()
        bind=[line for line in lines if re.search(r'\bbind\(',line)]
        connect=[line for line in lines if re.search(r'\bconnect\(',line)]
        ports={int(m.group(1)) for line in connect if (m:=re.search(r'sin_port=htons\((\d+)\)',line))}
        assert len(bind)==1 and 'sin_port=htons(0)' in bind[0] and len(connect)==8 and len(ports)==1
        port=next(iter(ports))
        assert 0<port<=65535 and any(re.search(r'\bgetsockname\(',line) and f'sin_port=htons({port})' in line for line in lines)
        sockets=[line for line in lines if re.search(r'\bsocket\(',line) and re.search(r'= \d+(?:<[^>]*>)?$',line)]
        accepted=[line for line in lines if re.search(r'\baccept4?\(',line) and re.search(r'= \d+(?:<[^>]*>)?$',line)]
        closes=[line for line in lines if re.search(r'\bclose\(',line) and 'TCP:' in line and re.search(r'= 0$',line)]
        shutdowns=[line for line in lines if re.search(r'\bshutdown\(',line) and re.search(r'= 0$',line)]
        sent=[int(m.group(1)) for line in lines if re.search(r'\b(?:sendto|sendmsg)\(',line) and (m:=re.search(r'= (\d+)$',line))]
        received=[int(m.group(1)) for line in lines if re.search(r'\b(?:recvfrom|recvmsg)\(',line) and (m:=re.search(r'= (\d+)$',line))]
        assert len(sockets)==9 and len(accepted)==8 and len(closes)==17 and len(shutdowns)==16,(sockets,accepted,closes,shutdowns)
        assert sent and received.count(0)==16 and sum(sent)==sum(received)>0,(sent,received)
        assert all(0<n<=64 for n in sent) and all(0<=n<=64 for n in received)
        print('event-http_actual_runtime='+json.dumps({'listenerPort':port,'createdSockets':len(sockets),
            'acceptedSockets':len(accepted),'closedSockets':len(closes),'halfCloses':len(shutdowns),
            'sendCalls':len(sent),'sendBytes':sum(sent),'receiveCalls':len(received),'receiveBytes':sum(received),
            'eofReads':received.count(0)},sort_keys=True),flush=True)

        prior=obj.read_bytes()
        rejected=root/'strict_external.o'
        report=root/'strict_external.safety.jsonl'
        _,events=invoke('strict-external-refusal',[cxc,*flags,'--strict',f'--safety-report={report}',
            '-c',fixture/'strict_external.cpp','-o',rejected],'reject')
        assert len(events)==1 and events[0]['kind']=='compile' and not rejected.exists() and obj.read_bytes()==prior
        rows=[json.loads(line) for line in report.read_text().splitlines() if line.strip()]
        assert rows[-1]['accepted'] is False and rows[-1]['errors']>0
        assert any(row.get('kind')=='diagnostic' and row.get('code')=='CXN0001' and row.get('line')==4 for row in rows),rows
        print('strict_external_actual_rejection='+json.dumps(rows,sort_keys=True),flush=True)
        print(f'S36_NATIVE_EVENT_HTTP_TRACE_PASS invocations={count} sessions=8 queue_rounds=8',flush=True)


if __name__=='__main__':
    main()
