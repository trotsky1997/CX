#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native expected storage selector change, scoped ordinary gate."""
import argparse
import json
import os
import re
import struct
import subprocess
import time
from pathlib import Path

LAYOUT_NAMES=('valueTagBytes','valueTagAlignment','errorTagBytes','errorTagAlignment',
              'mixedStorageBytes','mixedStorageAlignment','sameStorageBytes','sameStorageAlignment',
              'mixedExpectedBytes','mixedExpectedAlignment','sameExpectedBytes','sameExpectedAlignment')


def actual_layout(obj,symbols):
    # Read the actual compiler-emitted object containing the sizeof/
    # alignof values. ELF64 little-endian ET_REL st_value is the
    # section-relative offset; no guessed C++ record layout.
    data=obj.read_bytes()
    assert data[:6]==b'\x7fELF\x02\x01' and struct.unpack_from('<H',data,16)[0]==1
    candidates=[line.split() for line in symbols.splitlines()
                if line.split() and line.split()[-1]=='cxrt_expected_tag_layout']
    assert len(candidates)==1,candidates
    sym=candidates[0]
    assert sym[2]=='96' and sym[3]=='OBJECT' and sym[6].isdigit(),sym
    value=int(sym[1],16);index=int(sym[6]);size=int(sym[2])
    shoff=struct.unpack_from('<Q',data,40)[0]
    entsize,num=struct.unpack_from('<HH',data,58)
    assert entsize==64 and 0<index<num and shoff+entsize*num<=len(data)
    section=shoff+entsize*index
    assert struct.unpack_from('<I',data,section+4)[0]==1 # PROGBITS
    offset,extent=struct.unpack_from('<QQ',data,section+24)
    assert offset+extent<=len(data) and value<=extent and size<=extent-value
    values=struct.unpack_from('<12Q',data,offset+value)
    assert values[:4]==(1,1,1,1),values
    assert all(x>0 and y>0 and x%y==0 for x,y in zip(values[::2],values[1::2])),values
    return dict(zip(LAYOUT_NAMES,values)),sym


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true',help='matching refreshed SDK positive only')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixtures=cx/'tests/fixtures/s40-native-expected-tags'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_expected.hpp').resolve(strict=True)
    alternative=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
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

    obj=out/'tags.obj';dep=out/'tags.dependencies.json';diag=out/'tags.diagnostics.json'
    typed=out/'tags.typed.json'
    actual('positive',[*flags,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                       f'--typed-facts={typed}','-c',fixtures/'main.cpp','-o',obj],0)
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and typed.stat().st_size>0
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {wrapper,owned,alternative,frame/'dispatch_error.hpp'}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(frame)
               or x.is_relative_to(fixtures) or (not a.installed and x.is_relative_to(source)) for x in paths),paths
    symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True,timeout=30).stdout
    (out/'tags.symbols.txt').write_text(symbols)
    layout,symbol=actual_layout(obj,symbols)
    (out/'tags.layout.json').write_text(json.dumps({'values':layout,'symbol':symbol},indent=2))
    for suffix,cmd in (('groups.txt',['/usr/bin/readelf','-Wg',str(obj)]),
                       ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                       ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(cmd,capture_output=True,text=True,check=True,timeout=30)
        (out/f'tags.{suffix}').write_text(q.stdout)

    app=out/'tags.app';facts=out/'tags.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=json.loads(facts.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls

    negatives={}
    if not a.installed:
        for name in ('integer-tag','wrong-tag-payload'):
            refusal=out/f'{name}.obj';diag=out/f'{name}.diagnostics.json'
            actual(name,[*flags,f'--diagnostic-facts={diag}','-c',fixtures/f'{name}.cpp','-o',refusal],1)
            assert not refusal.exists()
            report=json.loads(diag.read_text());assert report['complete'] and not report['accepted']
            assert any(Path(x['location']['file']).name==name+'.cpp' and
                       any(word in x['message'].lower() for word in ('constructor','viable','matching','convert','conversion'))
                       for x in report['diagnostics']),report
            negatives[name]=report
    receipt={'status':'actual-native-ordinary-expected-tags-pass','actions':actions,
             'dependencies':d,'actualLayouts':layout,'layoutSymbol':symbol,
             'actualNegativeDiagnostics':negatives,'actualTargetSyscalls':calls,'linkProof':proof,
             'strictExpectedStorageProved':False,'expectedReturnAbiProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_EXPECTED_TAGS_ORDINARY_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
