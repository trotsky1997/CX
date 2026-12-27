#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact Native sysinfo provider direct/selected scope, bounded no-allocation witness."""
import argparse
import json
import os
import re
import struct
import subprocess
import time
from pathlib import Path

def load(p):return json.loads(p.read_text())
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--scope',choices=('direct','installed'),required=True)
    p.add_argument('--cxc',required=True,type=Path)
    p.add_argument('--cxc-root',type=Path)
    p.add_argument('--receipts',required=True,type=Path)
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    actions=[]
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-nostdinc','-nostdinc++','-O0']
    fixture=cx/'tests/fixtures/s40-physical-memory/memory.cpp'
    def actual(label,argv,expected,target=False):
        prefix=out/f'{label}.trace'
        events='execve,execveat,connect'
        if target:events+=',sysinfo,write,mmap,munmap,mremap,exit,exit_group'
        cmd=['strace','-ff','-ttt','-s','8192','-e','trace='+events,'-o',str(prefix),*map(str,argv)]
        if target:cmd.insert(1,'--kill-on-exit')
        before=time.monotonic_ns()
        try:q=subprocess.run(cmd,cwd=out,env=env,capture_output=True,timeout=30 if target else 120)
        except subprocess.TimeoutExpired as fail:
            (out/f'{label}.stdout').write_bytes(fail.stdout or b'')
            (out/f'{label}.stderr').write_bytes(fail.stderr or b'')
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','label':label,'elapsedNs':time.monotonic_ns()-before}))
            raise
        elapsed=time.monotonic_ns()-before
        (out/f'{label}.stdout').write_bytes(q.stdout);(out/f'{label}.stderr').write_bytes(q.stderr)
        files=list(out.glob(prefix.name+'.*'))
        raw='\n'.join(f.read_text(errors='replace') for f in files)
        execs=re.findall(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw)
        row={'label':label,'argv':list(map(str,argv)),'rc':q.returncode,'elapsedNs':elapsed,
            'actualExecs':execs,'traceBytes':sum(f.stat().st_size for f in files)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve(),execs
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected,(label,q.stderr)
        return q,raw

    objects=[]
    if a.scope=='direct':
        assert a.cxc_root is not None
        runtime=a.cxc_root.resolve(strict=True)/'sdk/runtime'
        provider=runtime/'native_physical_memory.cpp';private=runtime/'native_physical_memory_detail.hpp'
        header=runtime/'include/cx/native_physical_memory.hpp'
        flags=[*base,'-I',runtime/'include','-I',runtime]
        obj=out/'provider.obj';deps=out/'provider.dependencies.json';diag=out/'provider.diagnostics.json'
        actual('provider',[*flags,'-fno-exceptions',f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',provider,'-o',obj],0)
        d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted']
        assert d['objectBytes']==obj.stat().st_size and d['objectBytes']>0
        decl={Path(v['path']).resolve() for v in d['inputs']}
        assert {header,private,runtime/'kernel.hpp',provider}<=decl
        relocs=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
        symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True).stdout
        (out/'provider.relocations.txt').write_text(relocs);(out/'provider.symbols.txt').write_text(symbols)
        assert re.search(r'\bGLOBAL\s+DEFAULT\s+\S+\s+cxcrt_physical_memory_bytes\s*$',symbols,re.M)
        assert not any(x in relocs for x in ('cxcrt_allocate','cxcrt_deallocate','malloc','_Znwm'))
        objects.append(obj)
        flags=[*flags,'-DCX_DIRECT_MEMORY_HELPER=1']
    else:
        assert a.cxc_root is None
        flags=base
    obj=out/'memory.obj';deps=out/'memory.dependencies.json';diag=out/'memory.diagnostics.json'
    actual('fixture',[*flags,f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',fixture,'-o',obj],0)
    d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
    inputs={Path(v['path']).resolve() for v in d['inputs']}
    headers=[x for x in inputs if x.name=='native_physical_memory.hpp'];assert len(headers)==1
    if a.scope=='direct':
        assert headers[0]==header and private in inputs
    else:
        assert headers[0].is_relative_to(sdk/'sysroot') and not any(x.name=='native_physical_memory_detail.hpp' for x in inputs)
    relocs=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
    (out/'memory.relocations.txt').write_text(relocs)
    assert 'cxcrt_physical_memory_bytes' in relocs
    app=out/'memory.app';facts=out/'memory.link.json'
    actual('link',[*base,*objects,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof']
    assert proof['accepted'] and proof['validatedImage'] and proof['validatedInputs'] and proof['executableBytes']==app.stat().st_size
    if a.scope=='installed':
        assert proof['sdkPlatformMembersDecoded']==2 and proof['sdkPlatformMembersSelected']==1,proof
        assert Path(proof['sdkPlatformArchive']).resolve().is_relative_to(sdk/'sysroot')
    q,raw=actual('target',[app],42,True)
    assert len(q.stdout)==8 and not q.stderr,q.stdout
    measured=struct.unpack('<Q',q.stdout)[0]
    packet=re.findall(r'(?m)^\d+\.\d+\s+sysinfo\(\{.*?\btotalram=(\d+),.*?\bmem_unit=(\d+)\}\)\s+=\s+0$',raw)
    assert len(packet)==1,raw
    total,unit=map(int,packet[0]);assert total and unit and total*unit==measured
    assert not re.search(r'(?m)^\d+\.\d+\s+(?:mmap|munmap|mremap)\(',raw),raw
    writes=re.findall(r'(?m)^\d+\.\d+\s+write\(1,.*\)\s+=\s+(\d+)$',raw)
    assert sum(map(int,writes))==8,writes
    if a.scope=='direct':
        old=objects[0].read_bytes();dep=out/'provider.dependencies.json';old_dep=dep.read_bytes()
        safety=out/'strict.safety.jsonl'
        actual('strict-refusal',[*flags,'-fno-exceptions','--strict',f'--dependency-facts={dep}',f'--safety-report={safety}',
            '-c',provider,'-o',objects[0]],1)
        assert objects[0].read_bytes()==old and dep.read_bytes()==old_dep
        rows=[json.loads(l) for l in safety.read_text().splitlines() if l.strip()]
        assert rows[-1]['accepted'] is False and any(r.get('unsupported') is True for r in rows)
    result={'status':'actual-native-physical-memory-pass','scope':a.scope,'actualActions':actions,
        'actualSysinfoCalls':len(packet),'kernelTotalram':total,'kernelMemUnit':unit,
        'actualReturnedBytes':measured,'actualWitnessWriteBytes':sum(map(int,writes)),
        'actualTargetAllocationSyscalls':0,'actualCheckedHelperCases':14 if a.scope=='direct' else None,
        'fullNativeStrictSelfBootstrapAccepted':False,'linkProof':proof}
    (out/'observation.json').write_text(json.dumps(result,indent=2))
    print(json.dumps(result),flush=True)
    print('S40_NATIVE_PHYSICAL_MEMORY_ACTUAL_PASS',flush=True)
    return 0

if __name__=='__main__':raise SystemExit(main())
