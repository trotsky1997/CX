#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinary Native alternative and inherited-value ODR demand."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path

# Exact names from actual prior ELF symbol table. Check actual one-byte
# storage and relocation identity; record binding/group form without
# forcing the old weak-COMDAT representation.
MEMBERS={
    'false_value':'_ZN2cx2rt17integral_constantIbLb0EE5valueE',
    'true_value':'_ZN2cx2rt17integral_constantIbLb1EE5valueE',
    'dispatch_error_valid':'_ZN2cx2rt22native_expected_detail11alternativeIN4cxrt13DispatchErrorEE5validE',
    'u64_valid':'_ZN2cx2rt22native_expected_detail11alternativeImE5validE',
}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixtures=cx/'tests/fixtures/s40-native-expected-alternative-odr'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-fno-exceptions','-nostdinc','-nostdinc++','-O0','-I',frame]
    if not a.installed:base+=['-I',source]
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
        entry={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,
               'rc':q.returncode,'elapsedNs':time.monotonic_ns()-before,
               'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(entry);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(entry),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve()
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected,(label,q.stderr)
        return q,raw

    def observer(file,args):
        r=subprocess.run(args,capture_output=True,text=True,check=True,timeout=30).stdout
        (out/file).write_text(r)
        return r

    objects=[];physical={};definitions={member:0 for member in MEMBERS}
    for label in ('value-first','address-first'):
        obj=out/f'{label}.obj';dep=out/f'{label}.dependencies.json';diag=out/f'{label}.diagnostics.json'
        actual(label,[*base,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                      '-c',fixtures/f'{label}.cpp','-o',obj],0)
        assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
        d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
        assert json.loads(diag.read_text())['accepted']
        paths={Path(x['path']).resolve() for x in d['inputs']}
        assert {owned,frame/'dispatch_error.hpp'}<=paths
        assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(frame)
                   or x.is_relative_to(fixtures) or (not a.installed and x.is_relative_to(source)) for x in paths),paths
        assert not any(x.name in ('expected','native_expected.hpp','utility_core.hpp') for x in paths),paths
        syms=observer(f'{label}.symbols.txt',['/usr/bin/readelf','-Ws',str(obj)])
        groups=observer(f'{label}.groups.txt',['/usr/bin/readelf','-Wg',str(obj)])
        relocs=observer(f'{label}.relocations.txt',['/usr/bin/readelf','-Wr',str(obj)])
        observer(f'{label}.nm.txt',['/usr/bin/nm','-C',str(obj)])
        observer(f'{label}.machine.txt',['/usr/bin/objdump','-dr',str(obj)])
        data={}
        for member,mangled in MEMBERS.items():
            candidates=[line.split() for line in syms.splitlines() if line.split() and line.split()[-1]==mangled]
            assert len(candidates)==1,candidates
            row=candidates[0]
            defined=row[6].isdigit()
            if defined:
                assert row[2]=='1' and row[3]=='OBJECT' and row[4] in ('GLOBAL','WEAK','UNIQUE'),row
                definitions[member]+=1
            else:
                assert row[6]=='UND' and row[4] in ('GLOBAL','WEAK','UNIQUE'),row
            edges=[line for line in relocs.splitlines() if 'R_X86_64_' in line and mangled in line]
            assert edges,(member,relocs)
            data[member]={'symbol':row,'defined':defined,'comdatGroup':mangled in groups,'relocationEdges':edges}
        physical[label]={'members':data,'objectBytes':obj.stat().st_size,
                         'inputBytes':d['inputBytes'],'inputIdentities':d['inputIdentities'],'probeAttempts':d['probeAttempts']}
        objects.append(obj)
    assert all(n>=1 for n in definitions.values()),definitions
    app=out/'odr.app';facts=out/'link.json'
    actual('link',[*base,*objects,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=json.loads(facts.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    # Final executable may not preserve weak binding or symbol names; the
    # actual cross-TU runtime equality and nonalias checks observe identity.
    observer('linked.symbols.txt',['/usr/bin/readelf','-Ws',str(app)])
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls
    receipt={'status':'actual-native-ordinary-alternative-odr-pass','actions':actions,
             'physical':physical,'definitionCounts':definitions,'targetSyscalls':calls,'linkProof':proof,
             'strictRuntimeExpectedOwnershipProved':False,'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_EXPECTED_ALTERNATIVE_ODR_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
