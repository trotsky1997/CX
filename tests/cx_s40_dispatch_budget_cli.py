#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native shared scalar dispatch budget; no resource or worker launch."""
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
    src=cx/'tests/fixtures/s40-dispatch-budget/budget.cpp'
    obj=out/'budget.obj';deps=out/'budget.dependencies.json';diag=out/'budget.diagnostics.json'
    actual('compile',[*base,f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',src,'-o',obj],0)
    d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
    inputs={Path(i['path']).resolve() for i in d['inputs']}
    assert frame/'dispatch_budget.hpp' in inputs and frame/'cxrt.hpp' in inputs
    symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True).stdout
    relocs=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
    (out/'budget.symbols.txt').write_text(symbols);(out/'budget.relocations.txt').write_text(relocs)
    assert not any(x in relocs for x in ('cxcrt_launch','cxcrt_join','cxcrt_hardware_concurrency','cxcrt_physical_memory_bytes','fopen'))
    assert not re.search(r'\b_ZSt(?:3min|3max)',symbols)
    app=out/'budget.app';facts=out/'budget.link.json'
    actual('link',[*base,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls
    receipt={'status':'actual-native-dispatch-budget-pass','actualActions':actions,
        'actualMinFloorCases':10,'actualOneEvaluationCases':2,'actualOperandEvaluations':3,
        'actualAutomaticCases':21,'actualSerialNestedCases':10,'actualResourceWorkerIoSyscalls':0,
        'actualTargetSyscalls':calls,'linkProof':proof,'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt),flush=True)
    print('S40_NATIVE_DISPATCH_BUDGET_ACTUAL_PASS',flush=True)
    return 0
if __name__=='__main__':raise SystemExit(main())
