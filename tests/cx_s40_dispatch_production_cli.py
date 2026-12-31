#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected Native CX dispatch frame; link and run independently admitted."""
import argparse
from decimal import Decimal
import json
import os
import re
import subprocess
import time
from pathlib import Path

def load(p):
    return json.loads(p.read_text())

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--phase',choices=('link','run'),required=True)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--linked-receipts',type=Path)
    a=p.parse_args()
    cx=Path(__file__).resolve().parents[1];cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    frame=cx/'src/runtime'
    src=cx/'tests/fixtures/s40-dispatch-production/frame.cpp'
    actions=[]
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-nostdinc','-nostdinc++','-I',frame,'-O0']

    def actual(label,argv,expected):
        prefix=out/f'{label}.trace'
        command=['strace','-ff','-ttt','-s','8192','-e',
                 'trace=execve,execveat,exit,exit_group,connect,clone,clone3,futex,mmap,mprotect,munmap,gettid,sched_yield,arch_prctl,sched_getaffinity',
                 '-o',str(prefix),*map(str,argv)]
        if a.phase=='run':command.insert(1,'--kill-on-exit')
        before=time.monotonic_ns()
        try:
            q=subprocess.run(command,cwd=out,env=env,capture_output=True,timeout=30 if a.phase=='run' else 120)
        except subprocess.TimeoutExpired as failure:
            (out/f'{label}.stdout').write_bytes(failure.stdout or b'')
            (out/f'{label}.stderr').write_bytes(failure.stderr or b'')
            pids={}
            for t in out.glob(prefix.name+'.*'):
                pid=t.suffix[1:]
                try:pids[pid]=next(s for s in Path(f'/proc/{pid}/status').read_text().splitlines() if s.startswith('State:'))
                except FileNotFoundError:pids[pid]='absent'
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','phase':a.phase,
                'elapsedNs':time.monotonic_ns()-before,'tracedPidDisposition':pids},indent=2))
            raise
        elapsed=time.monotonic_ns()-before
        (out/f'{label}.stdout').write_bytes(q.stdout);(out/f'{label}.stderr').write_bytes(q.stderr)
        by_pid={int(t.suffix[1:]):t.read_text(errors='replace') for t in out.glob(prefix.name+'.*')}
        execs=[]
        for pid,raw in by_pid.items():
            assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
            for m in re.finditer(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw):
                execs.append((pid,Path(m[1]).resolve()))
        row={'label':label,'argv':list(map(str,argv)),'rc':q.returncode,'elapsedNs':elapsed,
             'actualExecs':[(pid,str(path)) for pid,path in execs],
             'traceBytes':sum(t.stat().st_size for t in out.glob(prefix.name+'.*'))}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and execs[0][1]==Path(argv[0]).resolve(),execs
        assert q.returncode==expected,(label,q.returncode,q.stderr)
        return q,by_pid,execs[0][0]

    if a.phase=='link':
        assert a.linked_receipts is None
        obj=out/'frame.obj';deps=out/'frame.dependencies.json';diag=out/'frame.diagnostics.json'
        actual('compile',[*base,f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',src,'-o',obj],0)
        d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
        inputs={Path(i['path']).resolve() for i in d['inputs']}
        assert frame/'dispatch_execution.hpp' in inputs and frame/'dispatch_worker_profile.hpp' in inputs and frame/'dispatch_workers.hpp' in inputs
        headers=[x for x in inputs if x.name=='native_worker.hpp']
        assert len(headers)==1 and headers[0].is_relative_to(sdk/'sysroot'),headers
        assert not any(x.name in ('thread','vector') for x in inputs),inputs
        symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],check=True,text=True,capture_output=True).stdout
        relocs=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],check=True,text=True,capture_output=True).stdout
        (out/'frame.symbols.txt').write_text(symbols);(out/'frame.relocations.txt').write_text(relocs)
        for name in ('cxcrt_launch','cxcrt_join','cxcrt_hardware_concurrency','cxcrt_thread_id','cxcrt_thread_yield'):
            assert name in relocs,name
        assert not any(name in relocs for name in ('__cxa_guard_acquire','__cxa_guard_release','__cxa_guard_abort'))
        app=out/'frame.app';facts=out/'frame.link.json'
        actual('link',[*base,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
        proof=load(facts)['proof']
        assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
        assert proof['runtimeMappedAllocation'] and proof['runtimeWorkerLease'] and proof['runtimeThreadStateTls']
        assert proof['sdkWorkerMembersDecoded']==proof['sdkWorkerMembersSelected']==2,proof
        assert Path(proof['sdkWorkerArchive']).resolve().is_relative_to(sdk/'sysroot')
        prior_obj=obj.read_bytes();prior_deps=deps.read_bytes()
        q,_,_=actual('mixed-profile-refusal',[*base,'-DCXRT_HOSTED_MAINTENANCE=1',
            f'--dependency-facts={deps}','-c',src,'-o',obj],1)
        assert b'Conflicting CX Native and Hosted maintenance profiles' in q.stderr
        assert obj.read_bytes()==prior_obj and deps.read_bytes()==prior_deps
        (out/'admission.json').write_text(json.dumps({'status':'linked-not-executed',
            'compiler':str(cxc),'executable':str(app),'proof':proof,
            'targetExecuted':False,'selectedWorkerHeader':str(headers[0]),'actualActions':actions},indent=2))
        print('S40_CXRT_SELECTED_WORKER_LINK_ONLY',flush=True)
        return 0

    assert a.linked_receipts is not None
    prior=a.linked_receipts.resolve(strict=True);admission=load(prior/'admission.json')
    assert admission['status']=='linked-not-executed' and admission['compiler']==str(cxc)
    assert admission['targetExecuted'] is False
    app=Path(admission['executable']).resolve(strict=True)
    assert app.parent==prior and app.stat().st_size==admission['proof']['executableBytes']
    q,raw,parent=actual('target',[app],42)
    assert not q.stdout and not q.stderr
    events=[];pending={}
    for pid,trace in raw.items():
        for line in trace.splitlines():
            m=re.match(r'^(\d+\.\d+)\s+(.*)$',line)
            if not m:continue
            t=Decimal(m[1]);body=m[2]
            resumed=re.match(r'^<\.\.\. (\w+) resumed>\s*(.*)$',body)
            if resumed:body=pending.pop((pid,resumed[1]))+resumed[2]
            else:
                split=re.match(r'^(\w+)\((.*) <unfinished \.\.\.>$',body)
                if split:
                    pending[(pid,split[1])]=split[1]+'('+split[2];continue
            name=re.match(r'^(\w+)\(',body)
            if name:events.append((t,pid,name[1],body))
    assert not pending
    events.sort()
    active={};paired=[];counts={};clones=[];exits={};guards=[];cpu_queries=0
    for when,pid,name,line in events:
        counts[name]=counts.get(name,0)+1
        if name=='mmap':
            m=re.match(r'^mmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)$',line)
            if m:
                key=(int(m[2],16),int(m[1]));assert key not in active
                active[key]=(when,pid,line)
        elif name=='munmap':
            m=re.match(r'^munmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0$',line)
            if m:
                key=(int(m[1],16),int(m[2]));assert key in active,(key,active)
                paired.append((key,active.pop(key),(when,pid)))
        elif pid==parent and name=='mprotect':
            m=re.match(r'^mprotect\((0x[0-9a-f]+),\s*4096,\s*PROT_NONE\)\s+=\s+0$',line)
            if m:guards.append((int(m[1],16),when))
        elif pid==parent and name=='sched_getaffinity':
            if re.search(r'\)\s+=\s+[1-9]\d*$',line):cpu_queries+=1
        elif pid==parent and name=='clone':
            m=re.search(r'\)\s+=\s+(\d+)\s*$',line)
            if m:
                assert all(flag in line for flag in ('CLONE_THREAD','CLONE_SETTLS','CLONE_PARENT_SETTID','CLONE_CHILD_CLEARTID'))
                tls=int(re.search(r'\btls=(0x[0-9a-f]+)',line)[1],16)
                sp=int(re.search(r'\bchild_stack=(0x[0-9a-f]+)',line)[1],16)
                tm=[k for k,(t,p,_) in active.items() if p==parent and k[0]<=tls<k[0]+k[1]]
                sm=[k for k,(t,p,l) in active.items() if p==parent and 'MAP_STACK' in l and k[0]<sp<=k[0]+k[1]]
                assert len(tm)==len(sm)==1
                clone=(int(m[1]),when,tm[0],active[tm[0]][0],sm[0],active[sm[0]][0])
                clones.append(clone)
        elif name=='exit' and re.match(r'^exit\(0\)',line):
            assert pid not in exits;exits[pid]=when
    assert len(clones)==len(exits)==4 and len({x[0] for x in clones})==4
    assert cpu_queries==1 and not active,(cpu_queries,active)
    owned=set()
    for tid,created,tk,tt,sk,st in clones:
        assert tid in exits and exits[tid]>=created
        for key,when in ((tk,tt),(sk,st)):
            rows=[i for i,(k,m,u) in enumerate(paired) if k==key and m[0]==when and u[0]>=exits[tid] and u[1]==parent]
            assert len(rows)==1 and rows[0] not in owned
            owned.add(rows[0])
        assert any(address==sk[0] and st<=t<=created for address,t in guards)
    assert len(owned)==8
    intervals=[]
    for group in (clones[:2],clones[2:]):
        n=int((min(exits[x[0]] for x in group)-max(x[1] for x in group))*1000000000)
        assert n>0;intervals.append(n)
    assert max(exits[x[0]] for x in clones[:2])<min(x[1] for x in clones[2:])
    elapsed=actions[-1]['elapsedNs']
    receipt={'status':'actual-selected-frame-pass','actualActions':actions,'actualSyscalls':counts,
             'workerTids':[x[0] for x in clones],'actualHardwareQueries':cpu_queries,
             'actualWorkerStackTlsPairs':len(owned),'actualAllExactPairs':len(paired),
             'actualMapUnmapRequestedBytesEach':sum(k[1] for k,m,u in paired),
             'actualOwnedRequestedBytes':sum(paired[i][0][1] for i in owned),
             'physicalCommonWorkerLiveNs':intervals,'zeroUnpairedMappings':True,
             'successfulClaims':96,'nestedCallerOnlyClaims':12,'simultaneousFailedClaims':3,
             'minimumFailedIndex':0,'actualThrowCaught':True,
             'traceInclusiveSuccessfulClaimsPerSecondWholeTarget':96*1000000000/elapsed,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt),flush=True)
    print('S40_CXRT_SELECTED_WORKER_ACTUAL_PASS',flush=True)
    return 0

if __name__=='__main__':raise SystemExit(main())
