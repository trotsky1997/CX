#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual Native local system foundation filesystem/process/environment trace."""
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
    fixture=Path(__file__).resolve().parent/'fixtures/s35-system'
    sdk=cxc.parent.parent
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s35-system-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={'PATH':'/usr/bin:/bin','HOME':str(root),'NO_COLOR':'1','LC_ALL':'C','CX_TRACE_AMBIENT_ONLY':'parent-marker'}
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','--sdk-component=system','-I',support,'-I',root,'-O0']
        targets=set()
        children=set()
        actual_syscalls=('connect','socket','openat','read','write','close','newfstatat','fstat','statx','readlink','getdents64','mmap','munmap','brk','rename','renameat','renameat2','unlink','unlinkat','fsync','fdatasync','pipe','pipe2','dup2','dup3','fcntl','clone','clone3','fork','vfork','wait4','waitid','execve','execveat','poll','ppoll','kill','clock_gettime')

        def audit(prefix,label):
            events,file_calls,total=[],Counter(),0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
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
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv and '--sdk-component=system' in argv
                    else:
                        assert argv[1:3]==['sdk','inspect']
                else:
                    assert exe in targets or exe in children,(label,exe)
                    kind='child' if exe in children else 'target'
                    if kind=='child':
                        assert 'TRACE_TOKEN=fixture=42' in m[0] and 'CX_TRACE_AMBIENT_ONLY' not in m[0],m[0]
                        assert ('TRACE_MODE=normal' in m[0]) != ('TRACE_MODE=error' in m[0]),m[0]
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
            call=[args.strace,'-ff','-ttt','-yy','-v','-s','8192','-e',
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

        query,events=invoke('system-inspect',[cxc,'sdk','inspect','--root',sdk,'--target','linux-x64','--component','system','--json'],0)
        assert len(events)==1 and events[0]['kind']=='query'
        discovery=json.loads(query.stdout)
        assert discovery['accepted'] is True and discovery['frontend']=='CXCfronted'
        assert discovery['selectedComponents']==['core','system']
        component=discovery['components']['system']
        assert component['kind']=='native-system-runtime' and component['archiveMembers']==1
        sysarchive=Path(component['archive'])
        assert sysarchive.is_relative_to(sdk) and sysarchive.is_file()
        assert component['archiveBytes']==sysarchive.stat().st_size
        assert discovery['work']['systemHeaderFiles']==1 and discovery['work']['systemHeaderBytes']==0
        assert discovery['work']['systemArchiveBytes']==sysarchive.stat().st_size and discovery['work']['systemArchiveMembers']==1
        print('system_actual_discovery='+json.dumps(discovery,sort_keys=True),flush=True)

        def compile_link(source,name,child=False):
            obj=root/(name+'.obj')
            _,events=invoke(name+'-compile',[cxc,*flags,'-c',fixture/source,'-o',obj],0)
            assert len(events)==1 and events[0]['kind']=='compile' and '--strict' not in events[0]['argv']
            assert obj.read_bytes().startswith(b'\x7fELF')
            app=root/name
            proof_file=root/(name+'.link.json')
            _,events=invoke(name+'-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',proof_file,'-o',app],0)
            assert len(events)==1 and events[0]['kind']=='link'
            proof=json.loads(proof_file.read_text())['proof']
            assert proof['accepted'] is True and proof['validatedInputs'] is True and proof['validatedImage'] is True
            assert proof['linker']=='cxclinker' and app.read_bytes().startswith(b'\x7fELF')
            assert proof['executableBytes']==app.stat().st_size
            assert proof['sdkSystemArchive']==str(sysarchive)
            assert proof['sdkSystemMembersDecoded']==proof['sdkSystemMembersSelected']==1
            if child:
                children.add(app)
            else:
                targets.add(app)
            print(name+'_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,
                'executableBytes':app.stat().st_size,'link':proof},sort_keys=True),flush=True)
            return app,obj

        child,child_obj=compile_link('child.cpp','task-child',True)
        parent,parent_obj=compile_link('parent.cpp','task-parent')
        # Only a task-owned private cwd, task-authored ELF child and small
        # controlled local files enter the runtime. No command/shell.
        (root/'occupied.tmp').write_bytes(b'owned-prior-temp')
        (root/'data.bin').write_bytes(b'prior-target')
        _,events=invoke('system-run',[parent],42)
        assert len(events)==4 and events[0]['kind']=='target' and events[0]['exit']==42,events
        actual_children=[e for e in events if e['kind']=='child']
        assert len(actual_children)==3 and all(Path(e['exe'])==child for e in actual_children)
        assert [e['argv'][-1] for e in actual_children]==['n','e','n']
        assert actual_children[0]['exit']==42 and actual_children[1]['exit']==7
        assert actual_children[2]['exit']==42 or actual_children[2]['signal']=='SIGKILL'
        assert (root/'data.bin').read_bytes()==bytes((15*11+i*7)&255 for i in range(64))
        assert (root/'occupied.tmp').read_bytes()==b'owned-prior-temp'
        assert not (root/'transaction.tmp').exists() and not (root/'absent.bin').exists()
        parent_trace=(receipts/f"system-run.trace.{events[0]['pid']}").read_text(errors='replace')
        rename_success=sum(1 for line in parent_trace.splitlines()
                           if re.search(r'\brename(?:at2?)?\(',line) and 'transaction.tmp' in line
                               and 'data.bin' in line and re.search(r'= 0$',line))
        sync_success=sum(1 for line in parent_trace.splitlines()
                         if re.search(r'\b(?:fsync|fdatasync)\(',line) and re.search(r'= 0$',line))
        data_writes=[int(m.group(1)) for line in parent_trace.splitlines()
                     if 'transaction.tmp' in line and (m:=re.search(r'\bwrite\(.*\)\s+=\s+(\d+)$',line))]
        data_reads=[int(m.group(1)) for line in parent_trace.splitlines()
                    if 'data.bin' in line and (m:=re.search(r'\bread\(.*\)\s+=\s+(\d+)$',line))]
        assert rename_success==16 and sync_success==32 and data_writes==[64]*16,(rename_success,sync_success,data_writes)
        assert len(data_reads)==36 and sum(data_reads)==1097,data_reads
        for event in actual_children:
            assert re.search(r'\bwait4\('+event['pid']+r',.*\)\s+=\s+'+event['pid']+r'$',parent_trace,re.M),event
        print('system_actual_runtime='+json.dumps({'successfulRenames':rename_success,'successfulSyncs':sync_success,
            'dataWriteCalls':len(data_writes),'dataBytesWritten':sum(data_writes),
            'dataReadCalls':len(data_reads),'dataBytesRead':sum(data_reads),
            'children':actual_children},sort_keys=True),flush=True)

        accepted_parent=parent_obj.read_bytes()
        rejected=root/'strict_external.o'
        report=root/'strict_external.safety.jsonl'
        result,events=invoke('strict-external-refusal',[cxc,*flags,'--strict',f'--safety-report={report}',
            '-c',fixture/'strict_external.cpp','-o',rejected],'reject')
        assert not rejected.exists() and parent_obj.read_bytes()==accepted_parent
        assert report.is_file()
        rows=[json.loads(line) for line in report.read_text().splitlines() if line.strip()]
        assert rows[-1]['accepted'] is False and rows[-1]['errors']>0
        assert any(row.get('kind')=='diagnostic' and row.get('code')=='CXN0001' and row.get('line')==4 for row in rows),rows
        print('strict_external_actual_rejection='+json.dumps(rows,sort_keys=True),flush=True)
        print(f'S35_NATIVE_SYSTEM_TRACE_PASS invocations={count} filesystem_transactions=16 child_execs=3 strict_refusals=1',flush=True)


if __name__=='__main__':
    main()
