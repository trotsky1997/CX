#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real joinable Native provider admission; execution is a separate authorized phase."""
import argparse
import ast
from decimal import Decimal
import json
import os
import re
import subprocess
import time
from pathlib import Path

Q = r'"(?:[^"\\]|\\.)*"'
EXEC = re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+Q+r'), \[(.*?)\],.*\)\s+=\s+0$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--phase',choices=('link','run'),required=True)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--linked-receipts',type=Path,help='actual successful previous link-only receipt')
    p.add_argument('--strace',default='strace')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cxc_source=a.cxc_root.resolve(strict=True);cx_source=Path(__file__).resolve().parents[1]
    worker_source=cxc_source/'sdk/runtime/threads.cpp'
    tls_source=cxc_source/'sdk/runtime/tls_storage.cpp'
    include=cxc_source/'sdk/runtime/include'
    frame=cx_source/'src/runtime'
    fixtures=cx_source/'tests/fixtures/s40-dispatch-workers'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),NO_COLOR='1',LC_ALL='C')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime',
          '-ffreestanding','-nostdinc','-nostdinc++','-I',include,'-I',frame,'-O0']
    records=[]

    def actual(label,argv,expected=None):
        prefix=out/f'{label}.trace'
        before=time.monotonic_ns()
        command=[a.strace,'-ff','-ttt','-s','8192','-e',
            'trace=execve,execveat,exit,exit_group,connect,clone,clone3,futex,mmap,mprotect,munmap,gettid,sched_yield,arch_prctl',
            '-o',str(prefix),*map(str,argv)]
        if a.phase=='run':
            command.insert(1,'--kill-on-exit')
        try:
            proc=subprocess.run(command,cwd=out,env=env,capture_output=True,
                                timeout=30 if a.phase=='run' else 120)
        except subprocess.TimeoutExpired as failure:
            # strace's PTRACE_O_EXITKILL containment covers its traced
            # children if the tracer is killed by subprocess.run. Retain
            # failure streams and actual raw traces, never auto-rerun.
            (out/f'{label}.stdout').write_bytes(failure.stdout or b'')
            (out/f'{label}.stderr').write_bytes(failure.stderr or b'')
            if a.phase=='run':
                pids=[int(t.suffix[1:]) for t in out.glob(prefix.name+'.*')]
                disposition={}
                for pid in pids:
                    try:
                        status=Path(f'/proc/{pid}/status').read_text()
                        disposition[str(pid)]=next(line for line in status.splitlines() if line.startswith('State:'))
                    except FileNotFoundError:
                        disposition[str(pid)]='absent'
                (out/'timeout.json').write_text(json.dumps({
                    'label':label,'status':'timeout-refused','targetAccepted':False,
                    'elapsedNs':time.monotonic_ns()-before,'hardTimeoutSeconds':30,
                    'killOnTracerExit':True,'tracedPidDisposition':disposition},indent=2))
            raise
        elapsed=time.monotonic_ns()-before
        (out/f'{label}.stdout').write_bytes(proc.stdout)
        (out/f'{label}.stderr').write_bytes(proc.stderr)
        trace_files=sorted(out.glob(prefix.name+'.*'))
        events=[]
        for trace in trace_files:
            raw=trace.read_text(errors='replace')
            assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw),trace
            for e in EXEC.finditer(raw):
                events.append({'exe':ast.literal_eval(e[2]),'pid':int(trace.suffix[1:]),
                               'argv':[ast.literal_eval(x) for x in re.findall(Q,e[3])]})
        assert len(events)==1 and Path(events[0]['exe']).resolve()==Path(argv[0]).resolve(),events
        item={'label':label,'actualExec':events[0],'exit':proc.returncode,'elapsedNs':elapsed,
              'traceBytes':sum(t.stat().st_size for t in trace_files)}
        records.append(item)
        (out/'actual-actions.json').write_text(json.dumps(records,indent=2))
        print(json.dumps(item),flush=True)
        if expected is not None:assert proc.returncode==expected,(label,proc.stderr)
        return proc,trace_files,events[0]['pid']

    if a.phase=='link':
        assert a.linked_receipts is None
        objects={}
        for label,src in (('provider-worker',worker_source),('provider-tls',tls_source),
                          ('overlap',fixtures/'overlap.cpp'),('eh',fixtures/'eh.cpp')):
            obj=out/f'{label}.obj'
            diag=out/f'{label}.diagnostics.json';deps=out/f'{label}.dependencies.json'
            proc,_,_=actual(label,[*base,f'--diagnostic-facts={diag}',f'--dependency-facts={deps}','-c',src,'-o',obj])
            if proc.returncode:
                assert not obj.exists(),label
                (out/'admission.json').write_text(json.dumps({'status':'compile-blocked','label':label,
                    'compiler':str(cxc),'actualActions':records,'targetExecuted':False},indent=2))
                return 1
            assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
            d=json.loads(deps.read_text());j=json.loads(diag.read_text())
            assert d['accepted'] and d['complete'] and j['accepted'] and d['objectBytes']==obj.stat().st_size
            symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True).stdout
            relocations=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
            (out/f'{label}.symbols.txt').write_text(symbols)
            (out/f'{label}.relocations.txt').write_text(relocations)
            objects[label]=obj
            if label=='provider-worker':
                for required in ('cxcrt_launch','cxcrt_join','cxcrt_hardware_concurrency','cxcrt_thread_id','cxcrt_thread_yield'):
                    assert re.search(r'\bGLOBAL\s+DEFAULT\s+\S+\s+'+required+r'\s*$',symbols,re.M),required
                assert '__cppgm_finish_thread' in relocations
                lease_header=(include/'cx/native_worker_lease_abi.hpp').resolve(strict=True)
                assert lease_header in {Path(x['path']).resolve() for x in d['inputs']}
                assert '__cppgm_worker_reserve' in relocations and '__cppgm_worker_release' in relocations
                assert not re.search(r'\bGLOBAL\s+DEFAULT\s+\S+\s+cxcrt_detach\s*$',symbols,re.M)
            if label=='provider-tls':
                for required in ('cxcrt_make_tls','cxcrt_free_tls','cxcrt_stack_bounds'):
                    assert re.search(r'\bGLOBAL\s+DEFAULT\s+\S+\s+'+required+r'\s*$',symbols,re.M),required
                assert '__cppgm_tls_template_alignment' in relocations
        links={}
        for label in ('overlap','eh'):
            app=out/f'{label}.app';facts=out/f'{label}.link.json'
            proc,_,_=actual(label+'-link',[*base,objects[label],objects['provider-worker'],
                objects['provider-tls'],'--linker=cxclinker','--link-facts',facts,'-o',app])
            if proc.returncode:
                assert not app.exists()
                (out/'admission.json').write_text(json.dumps({'status':'link-blocked','label':label,
                    'compiler':str(cxc),'actualActions':records,'targetExecuted':False},indent=2))
                return 1
            proof=json.loads(facts.read_text())['proof']
            assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
            assert proof['linker']=='cxclinker' and proof['executableBytes']==app.stat().st_size
            assert proof['runtimeTlsMemoryBytes']>0
            assert proof['runtimeTlsBlockBytes']==proof['runtimeTlsMemoryBytes']+32,proof
            links[label]={'path':str(app),'proof':proof}
        old=objects['overlap'].read_bytes()
        old_deps=(out/'overlap.dependencies.json').read_bytes()
        proc,_,_=actual('copy-refusal',[*base,f'--dependency-facts={out/"overlap.dependencies.json"}',
            '-c',fixtures/'copy_refusal.cpp','-o',objects['overlap']])
        assert proc.returncode!=0 and objects['overlap'].read_bytes()==old and (out/'overlap.dependencies.json').read_bytes()==old_deps
        assert 'copy_refusal.cpp:' in proc.stderr.decode(errors='replace')
        safety=out/'strict.safety.jsonl'
        proc,_,_=actual('strict-refusal',[*base,'--strict',f'--safety-report={safety}',
            f'--dependency-facts={out/"overlap.dependencies.json"}','-c',fixtures/'overlap.cpp','-o',objects['overlap']])
        assert proc.returncode!=0 and objects['overlap'].read_bytes()==old and (out/'overlap.dependencies.json').read_bytes()==old_deps
        rows=[json.loads(l) for l in safety.read_text().splitlines() if l.strip()]
        assert rows[-1]['accepted'] is False and any(x.get('code')=='CXN0001' and x.get('unsupported') is True for x in rows)
        admission={'status':'linked-not-executed','compiler':str(cxc),'links':links,
                   'providerObjects':{k:str(v) for k,v in objects.items()},'actualActions':records,
                   'targetExecuted':False,'concurrentExecutionProved':False,'workerLeaseAbi':'stable-token-v1'}
        (out/'admission.json').write_text(json.dumps(admission,indent=2))
        print('S40_DISPATCH_WORKER_LINK_ADMISSION_ONLY',flush=True)
        return 0

    assert a.linked_receipts is not None
    prior=a.linked_receipts.resolve(strict=True)
    admission=json.loads((prior/'admission.json').read_text())
    assert admission['status']=='linked-not-executed' and admission['compiler']==str(cxc)
    assert admission['targetExecuted'] is False and admission['workerLeaseAbi']=='stable-token-v1'
    observations={}
    # Root must separately authorize execution after actual allocator,
    # per-thread EH and TLS teardown closure. This stage never compiles
    # or substitutes anything from the link-only admission.
    for label in ('overlap','eh'):
        linked=admission['links'][label]
        app=Path(linked['path']).resolve(strict=True)
        assert app.parent==prior and app.stat().st_size==linked['proof']['executableBytes']
        proc,files,parent=actual(label+'-target',[app],42)
        assert not proc.stdout and not proc.stderr
        by_pid={int(t.suffix[1:]):t.read_text(errors='replace') for t in files}
        # Reconstruct strace's own split calls without counting a
        # resumed suffix twice. Retain actual timestamps of completion.
        pending = {}
        calls = []
        for pid,trace in by_pid.items():
            for line in trace.splitlines():
                part=re.match(r'^(\d+\.\d+)\s+(.*)$',line)
                if not part: continue
                when,body=Decimal(part[1]),part[2]
                resumed=re.match(r'^<\.\.\. (\w+) resumed>\s*(.*)$',body)
                if resumed:
                    key=(pid,resumed[1])
                    assert key in pending,(pid,body)
                    body=pending.pop(key)+resumed[2]
                else:
                    unfinished=re.match(r'^(\w+)\((.*) <unfinished \.\.\.>$',body)
                    if unfinished:
                        key=(pid,unfinished[1])
                        assert key not in pending,(pid,body)
                        pending[key]=unfinished[1]+'('+unfinished[2]
                        continue
                name=re.match(r'^(\w+)\(',body)
                if name: calls.append((when,pid,name[1],body))
        assert not pending,pending
        calls.sort()
        clones=[];maps=[];unmaps=[];syscalls={}
        for when,pid,name,body in calls:
            syscalls[name]=syscalls.get(name,0)+1
            if pid==parent and name=='clone':
                result=re.search(r'\)\s+=\s+(\d+)\s*$',body)
                if result:
                    assert all(x in body for x in ('CLONE_THREAD','CLONE_SETTLS','CLONE_CHILD_CLEARTID','CLONE_PARENT_SETTID')),body
                    tls=re.search(r'\btls=(0x[0-9a-f]+)',body)
                    stack=re.search(r'\bchild_stack=(0x[0-9a-f]+)',body)
                    assert tls and stack,body
                    clones.append((int(result[1]),int(tls[1],16),int(stack[1],16),when))
            if name=='mmap':
                mapped=re.match(r'^mmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)$',body)
                if mapped:maps.append((int(mapped[2],16),int(mapped[1]),when,pid,body))
            if name=='munmap':
                unmapped=re.match(r'^munmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0$',body)
                if unmapped:unmaps.append((int(unmapped[1],16),int(unmapped[2]),when,pid))
        assert len(clones)==3 and len({x[0] for x in clones})==3,clones
        stack_maps=[m for m in maps if m[3]==parent and 'MAP_STACK' in m[4]]
        assert len(stack_maps)==3,stack_maps
        tls_maps=[];exits=[];owned_stacks=[]
        for pid,tp,sp,created in clones:
            ended=[t for t,p,n,line in calls if p==pid and n=='exit' and re.match(r'^exit\(0\)',line)]
            assert len(ended)==1,(pid,ended)
            when=ended[0];exits.append(when)
            owned=[m for m in maps if m[3]==parent and m[2]<=created and m[0]<=tp<m[0]+m[1]]
            assert len(owned)==1,(tp,owned,maps)
            tls_maps.append(owned[0])
            assert any(u[0]==owned[0][0] and u[1]==owned[0][1] and u[2]>=when and u[3]==parent for u in unmaps),(pid,owned,unmaps)
            stack=[m for m in stack_maps if m[2]<=created and m[0]<sp<=m[0]+m[1]]
            assert len(stack)==1,(pid,sp,stack)
            owned_stacks.append(stack[0])
            assert any(p==parent and n=='mprotect' and re.match(r'^mprotect\('+hex(stack[0][0])+r',\s*4096,\s*PROT_NONE\)\s+=\s+0$',line) and t<=created for t,p,n,line in calls)
            assert any(u[0]==stack[0][0] and u[1]==stack[0][1] and u[2]>=when and u[3]==parent for u in unmaps),stack
        assert len(set(m[0] for m in tls_maps))==len(set(m[0] for m in owned_stacks))==3
        # A physical common-live interval complements the source
        # barriers (all owners reach gate; each claims once before drain;
        # all EH frames catch before their release). No throughput
        # assertion assumes scheduling speed or a made-up baseline.
        overlap_ns=int((min(exits)-max(x[3] for x in clones))*1000000000)
        assert overlap_ns>0,(clones,exits)
        lifecycle=sorted([(m[2],0,m) for m in maps]+[(u[2],1,u) for u in unmaps])
        active={};paired=[]
        for _,action,entry in lifecycle:
            key=entry[:2]
            if action==0:
                assert key not in active,entry
                active[key]=entry
            elif key in active:
                paired.append((active.pop(key),entry))
        owned_pairs=sum(m in tls_maps or m in owned_stacks for m,u in paired)
        assert owned_pairs==6
        remaining_pairs=[(m,u) for m,u in paired if m not in tls_maps and m not in owned_stacks]
        elapsed=records[-1]['elapsedNs']
        observations[label]={'parentPid':parent,'workerTids':[x[0] for x in clones],
            'realCloneCalls':len(clones),'workerTlsMapsReclaimed':len(tls_maps),
            'guardedStacksReclaimed':len(owned_stacks),'physicalCommonLiveNs':overlap_ns,
            'actualTargetExit':42,'actualTraceBytes':records[-1]['traceBytes'],
            'tracedTargetElapsedNs':elapsed,'actualSyscalls':syscalls,
            'successfulMapCalls':len(maps),'successfulMapRequestedBytes':sum(m[1] for m in maps),
            'successfulUnmapCalls':len(unmaps),'successfulUnmapRequestedBytes':sum(u[1] for u in unmaps),
            'ownedStackMapRequestedBytes':sum(m[1] for m in owned_stacks),
            'ownedTlsMapRequestedBytes':sum(m[1] for m in tls_maps),
            'otherExactMapUnmapPairs':len(remaining_pairs),
            'otherExactMapUnmapRequestedBytes':sum(m[1] for m,u in remaining_pairs),
            'unpairedMapsAtProcessExit':[{'address':hex(m[0]),'bytes':m[1],'pid':m[3]} for m in active.values()],
            'acceptedWorkerClaims':96 if label=='overlap' else None,
            'traceInclusiveClaimsPerSecond':96*1000000000/elapsed if label=='overlap' else None,
            'acceptedWorkerCatchAndTlsCleanup':3 if label=='eh' else None}
        print(json.dumps(observations[label]),flush=True)
    print('S40_DISPATCH_WORKERS_REAL_CONCURRENT_PASS',flush=True)
    (out/'observation.json').write_text(json.dumps({'status':'actual-concurrent-verified',
        'linkedReceipts':str(prior),'actualActions':records,'observations':observations,
        'fullNativeStrictSelfBootstrapAccepted':False},indent=2))
    return 0

if __name__=='__main__':
    raise SystemExit(main())
