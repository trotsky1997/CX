#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual cxrt primary dependency and complete public expected boundary."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true',help='matching refreshed selected positive; prior negative retained')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixtures=cx/'tests/fixtures/s40-native-expected-primary'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    primary=(headers/'cx/native_expected_primary.hpp').resolve(strict=True)
    public=(headers/'cx/native_expected.hpp').resolve(strict=True)
    alternative=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
    storage=(headers/'cx/native_expected_storage.hpp').resolve(strict=True)
    wrapper=(selected/'expected').resolve(strict=True)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-fno-exceptions','-nostdinc','-nostdinc++','-O0','-I',frame]
    if not a.installed:flags+=['-I',source]
    actions=[]

    def actual(label,argv,expected,target=False):
        prefix=out/f'{label}.trace'
        calls='execve,execveat,connect,open,openat,read,write,close,mmap,munmap,mremap,brk,clone,clone3,futex,exit,exit_group'
        command=['strace','--kill-on-exit','-ff','-ttt','-s','8192','-e','trace='+calls,'-o',str(prefix),*map(str,argv)]
        before=time.monotonic_ns()
        try:q=subprocess.run(command,cwd=out,env=env,capture_output=True,timeout=30 if target else 120)
        except subprocess.TimeoutExpired as fail:
            (out/f'{label}.stdout').write_bytes(fail.stdout or b'')
            (out/f'{label}.stderr').write_bytes(fail.stderr or b'')
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','label':label,'elapsedNs':time.monotonic_ns()-before}))
            raise
        (out/f'{label}.stdout').write_bytes(q.stdout);(out/f'{label}.stderr').write_bytes(q.stderr)
        fs=list(out.glob(prefix.name+'.*'))
        raw='\n'.join(f.read_text(errors='replace') for f in fs)
        execs=re.findall(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw)
        row={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,'rc':q.returncode,
             'elapsedNs':time.monotonic_ns()-before,'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve()
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected,(label,q.stderr)
        return q,raw

    def observer(label,argv):
        r=subprocess.run(argv,capture_output=True,text=True,check=True,timeout=30).stdout
        (out/label).write_text(r)
        return r

    objects=[];materials={}
    for label in ('primary-only','public-after-primary'):
        obj=out/f'{label}.obj';dep=out/f'{label}.dependencies.json';diag=out/f'{label}.diagnostics.json'
        typed=out/f'{label}.typed.json'
        actual(label,[*flags,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',f'--typed-facts={typed}',
                      '-c',fixtures/f'{label}.cpp','-o',obj],0)
        assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
        d=json.loads(dep.read_text())
        assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
        assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
        paths={Path(i['path']).resolve() for i in d['inputs']}
        assert {primary,alternative,storage,frame/'cxrt.hpp',frame/'dispatch_error.hpp'}<=paths,paths
        assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(frame)
                   or x.is_relative_to(fixtures) or (not a.installed and x.is_relative_to(source)) for x in paths),paths
        if label=='primary-only':
            assert not any(x.name in ('expected','native_expected.hpp') for x in paths),paths
        else:
            assert {wrapper,public}<=paths,paths
        syms=observer(f'{label}.defined.txt',['/usr/bin/nm','--defined-only',str(obj)])
        undef=observer(f'{label}.undefined.txt',['/usr/bin/nm','--undefined-only',str(obj)])
        relocs=observer(f'{label}.relocations.txt',['/usr/bin/readelf','-Wr',str(obj)])
        observer(f'{label}.elf.txt',['/usr/bin/readelf','-Wah',str(obj)])
        materials[label]={'dependencies':d,'defined':syms,'undefined':undef,'relocations':relocs}
        objects.append(obj)
    edges={}
    a_syms=materials['primary-only']['defined'].splitlines()
    b_undef=materials['public-after-primary']['undefined'].splitlines()
    b_relocs=materials['public-after-primary']['relocations'].splitlines()
    for name in ('primary_match','primary_error','primary_only_checks'):
        actual_symbols=[line.split()[-1] for line in a_syms if name in line]
        assert len(actual_symbols)==1,(name,actual_symbols)
        symbol=actual_symbols[0]
        assert any(line.split() and line.split()[-1]==symbol for line in b_undef),(name,b_undef)
        bound=[line for line in b_relocs if 'R_X86_64_' in line and symbol in line]
        assert bound,(name,b_relocs)
        edges[name]={'symbol':symbol,'actualRelocations':bound}
    app=out/'expected-primary.app';facts=out/'link.json'
    actual('link',[*flags,*objects,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=json.loads(facts.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls
    negative=None
    if not a.installed:
        label='primary-void-refusal';refused=out/f'{label}.obj';diag=out/f'{label}.diagnostics.json'
        actual(label,[*flags,f'--diagnostic-facts={diag}','-c',fixtures/f'{label}.cpp','-o',refused],1)
        assert not refused.exists()
        negative=json.loads(diag.read_text())
        assert negative['complete'] and not negative['accepted']
        assert any(Path(x['location']['file']).name==label+'.cpp' and 'incomplete' in x['message'].lower()
                   for x in negative['diagnostics']),negative
    receipt={'status':'actual-native-ordinary-expected-primary-boundary-pass','actions':actions,
             'materials':materials,'crossTuPhysicalEdges':edges,'actualTargetSyscalls':calls,
             'negative':negative,'linkProof':proof,'strictExpectedRuntimeProved':False,
             'strictVoidRuntimeProved':False,'strictExpectedAbiProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_EXPECTED_PRIMARY_BOUNDARY_ORDINARY_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
