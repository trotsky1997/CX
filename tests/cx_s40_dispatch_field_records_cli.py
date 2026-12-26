#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual dispatch types: ordinary ABI layout, Strict local fields and fail-closed controls."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path

def load(p):return json.loads(p.read_text())
def rows(p):return [json.loads(x) for x in p.read_text().splitlines() if x.strip()]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=cx/'src/runtime'
    fixture=cx/'tests/fixtures/s40-dispatch-field-records'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','-nostdinc','-nostdinc++','-I',frame,'-O0']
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
    objects={}
    for label in ('layout','local'):
        src=fixture/f'{label}.cpp';obj=out/f'{label}.obj'
        dep=out/f'{label}.dependencies.json';diag=out/f'{label}.diagnostics.json';typed=out/f'{label}.typed.json'
        flags=[*base,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',f'--typed-facts={typed}']
        if label=='local':
            flags.extend(['--strict',f'--safety-report={out/"local.safety.jsonl"}'])
        actual(label,[*flags,'-c',src,'-o',obj],0)
        assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01' and typed.stat().st_size>0
        d=load(dep);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
        inputs={Path(i['path']).resolve() for i in d['inputs']}
        assert frame/'dispatch_error.hpp' in inputs and frame/'dispatch_limits.hpp' in inputs
        assert frame/'cxrt.hpp' not in inputs and not any(i.name in ('expected','native_expected.hpp') for i in inputs)
        for suffix,cmd in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
            r=subprocess.run(cmd,capture_output=True,text=True,check=True).stdout
            (out/f'{label}.{suffix}').write_text(r)
        objects[label]=obj
    summary=rows(out/'local.safety.jsonl')[-1]
    assert summary['accepted'] is True
    assert summary['objectLayoutChecks']==2 and summary['objectLifetimeChecks']==4
    assert summary['memberAccessChecks']==36 and summary['objectMemoryRegions']==12,summary
    expected_wide={'wideRecordLayoutChecks':2,'wideRecordLifetimeChecks':4,
        'wideRecordEnumFields':1,'wideRecordU64Fields':5,'wideRecordEnumRegions':2,
        'wideRecordU64Regions':10,'wideRecordReads':24,'wideRecordWrites':12}
    assert all(summary[k]==v for k,v in expected_wide.items()),summary
    app=out/'local.app';facts=out/'local.link.json'
    actual('strict-local-link',[*base,objects['local'],'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('strict-local-target',[app],42,True)
    assert not q.stdout and not q.stderr
    target_calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in target_calls),target_calls
    obj=objects['local'];dep=out/'local.dependencies.json';prior_obj=obj.read_bytes();prior_dep=dep.read_bytes()
    negative={}
    for label in ('escape',):
        safety=out/f'{label}.safety.jsonl'
        q,_=actual(label,[*base,'--strict',f'--safety-report={safety}',f'--dependency-facts={dep}',
            '-c',fixture/f'{label}.cpp','-o',obj],1)
        assert obj.read_bytes()==prior_obj and dep.read_bytes()==prior_dep
        rejected=rows(safety);assert rejected[-1]['accepted'] is False
        findings=[r for r in rejected if 'code' in r]
        assert findings and (label+'.cpp') in q.stderr.decode(errors='replace'),findings
        negative[label]=findings
    receipt={'status':'actual-native-local-dispatch-fields-pass','actualActions':actions,
        'actualTypedLayoutAssertions':12,'actualLocalRecordObjects':4,
        'actualTypedMemberWrites':12,'actualMemberComparisons':24,
        'actualLocalStrictSummary':summary,'actualNegativeFindings':negative,
        'actualTargetSyscalls':target_calls,'linkProof':proof,
        'recordByValueAbiProved':False,'expectedAlternativeLifetimeProved':False,
        'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt),flush=True)
    print('S40_NATIVE_LOCAL_DISPATCH_FIELDS_ACTUAL_PASS',flush=True)
    return 0
if __name__=='__main__':raise SystemExit(main())
