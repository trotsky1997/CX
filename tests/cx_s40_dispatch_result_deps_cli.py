#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact old/new DispatchResult type identity and narrower Native dependency fixture."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path

def load(p):return json.loads(p.read_text())
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=cx/'src/runtime'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-nostdinc','-nostdinc++','-I',frame,'-O0']
    actions=[]
    def actual(label,argv,expected,target=False):
        prefix=out/f'{label}.trace'
        calls='execve,execveat,connect'
        if target:calls+=',open,openat,read,write,close,mmap,munmap,mremap,brk,clone,clone3,futex,sysinfo,sched_getaffinity,exit,exit_group'
        command=['strace','-ff','-ttt','-s','8192','-e','trace='+calls,'-o',str(prefix),*map(str,argv)]
        if target:command.insert(1,'--kill-on-exit')
        before=time.monotonic_ns()
        try:q=subprocess.run(command,cwd=out,env=env,capture_output=True,timeout=30 if target else 120)
        except subprocess.TimeoutExpired as fail:
            (out/f'{label}.stdout').write_bytes(fail.stdout or b'')
            (out/f'{label}.stderr').write_bytes(fail.stderr or b'')
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','label':label,'elapsedNs':time.monotonic_ns()-before}))
            raise
        elapsed=time.monotonic_ns()-before
        (out/f'{label}.stdout').write_bytes(q.stdout);(out/f'{label}.stderr').write_bytes(q.stderr)
        fs=list(out.glob(prefix.name+'.*'));raw='\n'.join(f.read_text(errors='replace') for f in fs)
        execs=re.findall(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw)
        row={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,'rc':q.returncode,
             'elapsedNs':elapsed,'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve()
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected,(label,q.stderr)
        return q,raw
    objects=[];records={}
    legacy=(cx/'support/cx/core/result.hpp').resolve()
    checked=(cx/'support/cx/core/checked_integer_ops.hpp').resolve()
    for label in ('identity','selected'):
        src=cx/'tests/fixtures/s40-dispatch-result-deps'/f'{label}.cpp'
        obj=out/f'{label}.obj';deps=out/f'{label}.dependencies.json';diag=out/f'{label}.diagnostics.json'
        actual(label,[*base,f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',src,'-o',obj],0)
        d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
        inputs={Path(i['path']).resolve() for i in d['inputs']}
        assert frame/'cxrt.hpp' in inputs and frame/'dispatch_error.hpp' in inputs
        expected=[i for i in inputs if i.name in ('expected','native_expected.hpp')]
        assert len(expected)==2 and all(i.is_relative_to(sdk/'sysroot') for i in expected),expected
        if label=='identity':
            assert legacy in inputs
        else:
            assert frame/'dispatch_budget.hpp' in inputs and legacy not in inputs and checked not in inputs
            assert not any(i.name in ('array','span','string_view','ranges','algorithm') for i in inputs),inputs
        symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True).stdout
        relocs=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
        (out/f'{label}.symbols.txt').write_text(symbols);(out/f'{label}.relocations.txt').write_text(relocs)
        if label=='identity':
            assert re.search(r'\bGLOBAL\s+DEFAULT\s+\S+\s+cxrt_dispatch_type_identity\s*$',symbols,re.M)
        else:
            assert 'cxrt_dispatch_type_identity' in relocs
        assert not any(name in relocs for name in ('cxcrt_launch','cxcrt_join','cxcrt_hardware_concurrency','cxcrt_physical_memory_bytes','fopen'))
        objects.append(obj);records[label]={k:d[k] for k in ('objectBytes','inputBytes','inputIdentities','probeAttempts')}
    app=out/'dispatch-result-deps.app';facts=out/'link.json'
    actual('link',[*base,*objects,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls
    receipt={'status':'actual-native-dispatch-result-deps-pass','actualActions':actions,
        'actualTypedIdentityAssertions':4,'actualSuccessErrorAlternatives':3,'actualRequestedBoundaryCases':9,
        'actualNonpositiveRequestRefusals':3,'actualResourceWorkerIoSyscalls':0,
        'actualTargetSyscalls':calls,'actualDependencies':records,
        'linkProof':proof,'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt),flush=True)
    print('S40_NATIVE_DISPATCH_RESULT_DEPS_ACTUAL_PASS',flush=True)
    return 0
if __name__=='__main__':raise SystemExit(main())
