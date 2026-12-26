#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual bounded Native test/logging/report trace."""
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
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--support',type=Path,required=True,help='actual public CX support headers')
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    p.add_argument('--resume-strict-receipts',type=Path,help='replay prior successful direct Strict compile/link/target then run missing negative and ordinary')
    p.add_argument('--prior-object',type=Path,help='existing accepted task object for preservation check during resume')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True)
    support=args.support.resolve(strict=True)
    fixture=Path(__file__).resolve().parent/'fixtures/s38-test-log'
    sdk=cxc.parent.parent
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s38-test-log-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-I',support,'-O0']
        targets=set()

        def audit(prefix,label):
            events,file_calls,total=[],Counter(),0
            for trace in sorted(prefix.parent.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
                file_calls.update({name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')})
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        # No undeclared host C++ standard library fallback.
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line),(label,line)
                matches=list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name)
                m=matches[0];last=EXIT.search(text)
                assert last,(label,trace.name)
                exe=Path(ast.literal_eval(m[2])).resolve()
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in argv else 'compile' if '-c' in argv else 'query'
                    assert kind!='query'
                    assert '--backend=native' in argv and '--compile-device=cpu' in argv
                else:
                    assert exe in targets,(label,exe)
                    kind='target'
                event={'exe':str(exe),'argv':argv,'start':m[1],'end':last[1],
                       'exit':int(last[2]),'kind':kind,'pid':trace.name.rsplit('.',1)[-1]}
                assert Decimal(event['end'])>=Decimal(event['start'])
                events.append(event)
            assert len(events)==1,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(file_calls),sort_keys=True)} trace_bytes={total}',flush=True)
            return events[0]

        def invoke(label,argv,expected):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            call=[args.strace,'-ff','-ttt','-s','8192','-e',
                'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk',
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            event=audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0 and event['kind']=='compile',(label,result)
            else:
                assert result.returncode==expected,(label,argv,result.stdout,result.stderr)
            return result,event

        def safety(path):
            rows=[json.loads(line) for line in path.read_text().splitlines() if line.strip()]
            assert rows and rows[0]['kind']=='policy' and rows[-1]['kind']=='summary'
            return rows[0],rows[-1],rows[1:-1]

        def compile_fixture(name,strict):
            source=fixture/(name+'.cpp')
            obj=root/(name+('.o' if strict else '.obj'))
            proof=root/(name+'.safety.jsonl')
            argv=[cxc,*flags]
            if strict:
                argv+=['--strict',f'--safety-report={proof}']
            else:
                deps=root/(name+'.dependencies.json')
                argv+=[f'--dependency-facts={deps}']
            argv+=['-c',source,'-o',obj]
            _,event=invoke(name+'-compile',argv,0)
            assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
            assert ('--strict' in event['argv'])==strict
            if strict:
                policy,summary,diags=safety(proof)
                assert policy['frontend']=='CXCfronted' and policy['backend']=='native' and policy['fullStrict'] is False
                assert policy['coreArrayScope']=='native-core-fixed-array-v1'
                assert summary['accepted'] is True and not diags and summary['objectBytes']==obj.stat().st_size
                assert summary['unsafe']==0 and summary['errors']==0
                print(name+'_actual_safety='+json.dumps({'policy':policy,'summary':summary},sort_keys=True),flush=True)
            else:
                assert not proof.exists()
                dependencies=json.loads(deps.read_text())
                assert dependencies['schema']=='cxc.native-tu-dependencies.v1' and dependencies['accepted'] is True and dependencies['complete'] is True
                inputs={Path(row['path']) for row in dependencies['inputs']}
                selected={support/relative for relative in (
                    'cx/test/native_test.hpp','cx/test/native_test_report.hpp',
                    'cx/logging/native_log.hpp','cx/model/native_model.hpp')}
                assert selected<=inputs,(selected,inputs)
                print(name+'_actual_dependencies='+json.dumps({'inputBytes':dependencies['inputBytes'],'inputIdentities':dependencies['inputIdentities'],'probeAttempts':dependencies['probeAttempts'],'selectedNativeHeaders':sorted(map(str,selected))},sort_keys=True),flush=True)
                summary=None
            app=root/name
            linkfacts=root/(name+'.link.json')
            _,event=invoke(name+'-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
            assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
            link=json.loads(linkfacts.read_text())['proof']
            assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
            assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
            targets.add(app)
            _,event=invoke(name+'-run',[app],42)
            assert event['kind']=='target'
            print(name+'_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
                'linkObjects':link['objects'],'relocations':link['relocations'],'strict':strict},sort_keys=True),flush=True)
            return summary,obj

        if args.resume_strict_receipts:
            old=args.resume_strict_receipts.resolve(strict=True)
            target_trace,=old.glob('strict_storage-run.trace.*')
            launch,=EXEC.finditer(target_trace.read_text(errors='replace'))
            target_path=Path(ast.literal_eval(launch[2]))
            assert target_path.is_absolute() and target_path.name=='strict_storage'
            targets.add(target_path.resolve())
            for label,kind in [('strict_storage-compile','compile'),('strict_storage-internal-link','link'),('strict_storage-run','target')]:
                event=audit(old/(label+'.trace'),label)
                assert event['kind']==kind and event['exit']==(42 if kind=='target' else 0)
            saved=(old.parent/'independent.log').read_text()
            facts=json.loads(next(line.split('=',1)[1] for line in saved.splitlines()
                                  if line.startswith('strict_storage_actual_safety=')))
            physical=json.loads(next(line.split('=',1)[1] for line in saved.splitlines()
                                    if line.startswith('strict_storage_physical=')))
            summary=facts['summary']
            assert summary['accepted'] is True and summary['unsafe']==0 and summary['errors']==0
            assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
            assert facts['policy']['coreArrayScope']=='native-core-fixed-array-v1'
            assert physical['strict'] is True and summary['objectBytes']==physical['objectBytes']
            print('strict_storage_replayed_actual_safety='+json.dumps(facts,sort_keys=True),flush=True)
            print('strict_storage_replayed_actual_physical='+json.dumps(physical,sort_keys=True),flush=True)
            safe_object=args.prior_object.resolve(strict=True) if args.prior_object else None
        else:
            summary,safe_object=compile_fixture('strict_storage',True)
        assert summary['arrayAliasChecks']>0 and summary['arrayLayoutChecks']>0 and summary['arrayLifetimeChecks']>0
        assert summary['arrayPhysicalRegions']==16,summary
        assert summary['arrayReadChecks']==32 and summary['arrayWriteChecks']==16
        assert summary['bytePhysicalRegions']==0
        assert summary['arrayBoundsChecks']==48
        previous=safe_object.read_bytes() if safe_object is not None else None

        negatives=[('strict_oob',5,'CX3001',False)]
        for name,line,code,unsupported in negatives:
            obj=root/(name+'.o')
            report=root/(name+'.safety.jsonl')
            result,_=invoke(name+'-refusal',[cxc,*flags,'--strict',f'--safety-report={report}',
                       '-c',fixture/(name+'.cpp'),'-o',obj],'reject')
            assert not obj.exists() and (safe_object is None or safe_object.read_bytes()==previous)
            policy,summary,diags=safety(report)
            assert summary['accepted'] is False and summary['errors']>0 and diags
            assert any(row['code']==code and row['line']==line and row['unsupported'] is unsupported for row in diags),diags
            print(name+'_actual_rejection='+json.dumps(diags,sort_keys=True),flush=True)
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert f'{name}.cpp:{line}:' in raw

        compile_fixture('ordinary_test_log',False)
        print(f'S38_TEST_LOG_TRACE_PASS invocations={count} replayed_invocations={3 if args.resume_strict_receipts else 0} strict_physical_cells=16 strict_refusals={len(negatives)} ordinary_integrated_test_log=1',flush=True)


if __name__=='__main__':
    main()
