#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native expected aggregate storage change, scoped ordinary gate."""
import argparse
import json
import os
import re
import struct
import subprocess
import time
from pathlib import Path

LAYOUT_NAMES=('mixedStorageBytes','mixedStorageAlignment','sameStorageBytes','sameStorageAlignment',
              'voidStorageBytes','voidStorageAlignment','mixedExpectedBytes','mixedExpectedAlignment',
              'sameExpectedBytes','sameExpectedAlignment','voidExpectedBytes','voidExpectedAlignment')
PRIOR_SHARED=('mixedStorageBytes','mixedStorageAlignment','sameStorageBytes','sameStorageAlignment',
              'mixedExpectedBytes','mixedExpectedAlignment','sameExpectedBytes','sameExpectedAlignment')


def actual_layout(obj,symbols):
    # Read the actual compiler-emitted object containing the sizeof/
    # alignof values. ELF64 little-endian ET_REL st_value is the
    # section-relative offset; no guessed C++ record layout.
    data=obj.read_bytes()
    assert data[:6]==b'\x7fELF\x02\x01' and struct.unpack_from('<H',data,16)[0]==1
    candidates=[line.split() for line in symbols.splitlines()
                if line.split() and line.split()[-1]=='cxrt_expected_aggregate_layout']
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
    assert all(x>0 and y>0 and x%y==0 for x,y in zip(values[::2],values[1::2])),values
    return dict(zip(LAYOUT_NAMES,values)),sym


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--prior-tags',type=Path,required=True,help='retained actual CP46 tag gate physical layout receipt')
    mode=p.add_mutually_exclusive_group()
    mode.add_argument('--installed',action='store_true',help='matching refreshed SDK positive only')
    mode.add_argument('--resume-compile',type=Path,help='retain accepted actual direct object/typed/LowIR receipts; run only link/target/negative controls')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixtures=cx/'tests/fixtures/s40-native-expected-storage'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_expected.hpp').resolve(strict=True)
    alternative=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
    storage=(headers/'cx/native_expected_storage.hpp').resolve(strict=True)
    prior=json.loads((a.prior_tags.resolve(strict=True)/'observation.json').read_text())
    assert prior['status']=='actual-native-ordinary-expected-tags-pass' and [x['rc'] for x in prior['actions']][:3]==[0,0,42]
    prior_layout=prior['actualLayouts']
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

    retained_compile=None;retained_bytes={}
    material=out
    if a.resume_compile is not None:
        material=a.resume_compile.resolve(strict=True)
        prior_actions=json.loads((material/'actual-actions.json').read_text())
        assert len(prior_actions)==1 and prior_actions[0]['label']=='positive' and prior_actions[0]['rc']==0
        retained_compile=prior_actions[0]
        assert Path(retained_compile['argv'][0]).resolve()==cxc
        assert Path(retained_compile['argv'][-3]).resolve()==fixtures/'main.cpp'
        assert Path(retained_compile['argv'][-1]).resolve()==material/'storage.obj'
        assert retained_compile['elapsedNs']==1849476350 and retained_compile['traceBytes']==640062
        assert retained_compile['actualExecs']==[str(cxc)]
    obj=material/'storage.obj';dep=material/'storage.dependencies.json';diag=material/'storage.diagnostics.json'
    typed=material/'storage.typed.json';compile_facts=material/'storage.compile-facts.json'
    if a.resume_compile is None:
        actual('positive',[*flags,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           f'--typed-facts={typed}',f'--emit-compile-facts={compile_facts}','-c',fixtures/'main.cpp','-o',obj],0)
    else:
        retained_bytes={str(f):f.read_bytes() for f in (obj,dep,diag,typed,compile_facts)}
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and typed.stat().st_size>0
    typed_facts=json.loads(typed.read_text())
    assert typed_facts['accepted'] and typed_facts['safety']=='ordinary-native'
    assert Path(typed_facts['source']).resolve()==fixtures/'main.cpp'
    actual_facts=json.loads(compile_facts.read_text())
    assert actual_facts['factsSchema']=='cxc.lowir-facts.v1' and actual_facts['ok']
    assert actual_facts['requested']=='cpu' and actual_facts['loweringDevice']=='cpu'
    assert Path(actual_facts['input']).resolve()==fixtures/'main.cpp'
    mixed_facts=[f for f in actual_facts['functions'] if f.get('name')=='local_mixed_shape']
    assert len(mixed_facts)==1,actual_facts['functions']
    mixed=mixed_facts[0]
    for key in ('cfg','useDef','pointerOrigins','dominators','stackLifetime','feasibleCfg'):
        f=mixed[key]
        assert f['status']=='computed' and f['attempted'] and f['completed'] and f['device']=='cpu' and not f['fallback'],(key,f)
    unsupported=[{'function':f['name'],'stage':key,'fact':v}
                 for f in actual_facts['functions'] for key,v in f.items()
                 if isinstance(v,dict) and v.get('status')=='unsupported']
    # The actual whole report is incomplete. Retain all unsupported
    # stages and never convert ordinary facts into Strict admission.
    if retained_compile is not None:
        assert actual_facts['complete'] is False and obj.stat().st_size==26792
        assert mixed['nativeStrictLifetime']['status']=='unsupported'
        assert len(mixed['cfg']['blockIds'])==10
    entities={e['id']:e for e in typed_facts['entities']}
    types={t['id']:t for t in typed_facts['types']}
    def observe(line,column,name):
        found=[e for e in typed_facts['expressions'] if e.get('line')==line and e.get('column')==column
               and Path(e['file']).resolve()==fixtures/'main.cpp' and e.get('entityId') is not None
               and entities[e['entityId']]['name']==name]
        assert len(found)==1,(line,column,name,found)
        e=found[0]
        return {'expression':e,'entity':entities[e['entityId']],'type':types[e['typeId']]}
    field_chain={
        'valueOwner':observe(41,8,'value'),'valueField':observe(41,14,'value'),
        'errorOwner':observe(42,8,'error'),'errorField':observe(42,14,'error'),
        'errorKind':observe(42,20,'kind'),'errorEnumerator':observe(42,43,'callback_failed'),
        'errorIndexOwner':observe(43,8,'error'),'errorIndexField':observe(43,14,'error'),
        'errorIndex':observe(43,20,'index')}
    assert field_chain['valueOwner']['type']==field_chain['errorOwner']['type']
    assert field_chain['errorOwner']['entity']==field_chain['errorIndexOwner']['entity']
    assert field_chain['errorField']['entity']==field_chain['errorIndexField']['entity']
    assert field_chain['valueField']['type']==field_chain['errorIndex']['type']
    assert field_chain['valueField']['type']['fundamental']=='unsigned long int'
    assert field_chain['errorKind']['type']==field_chain['errorEnumerator']['type']
    assert field_chain['errorKind']['type']['kind']=='enum' and field_chain['errorField']['type']['kind']=='class'
    (out/'storage.local-observed-facts.json').write_text(json.dumps({
        'wholeLowirOk':actual_facts['ok'],'wholeLowirComplete':actual_facts['complete'],
        'actualUnsupportedStages':unsupported,'localFacts':mixed,'actualTypedFieldChains':field_chain},indent=2))
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {wrapper,owned,alternative,storage,frame/'dispatch_error.hpp'}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(frame)
               or x.is_relative_to(fixtures) or (not a.installed and x.is_relative_to(source)) for x in paths),paths
    symbols=subprocess.run(['/usr/bin/readelf','-Ws',str(obj)],capture_output=True,text=True,check=True,timeout=30).stdout
    (out/'storage.symbols.txt').write_text(symbols)
    layout,symbol=actual_layout(obj,symbols)
    assert all(layout[k]==prior_layout[k] for k in PRIOR_SHARED),(layout,prior_layout)
    (out/'storage.layout.json').write_text(json.dumps({'values':layout,'symbol':symbol,'retainedPriorShared':{k:prior_layout[k] for k in PRIOR_SHARED}},indent=2))
    for suffix,cmd in (('groups.txt',['/usr/bin/readelf','-Wg',str(obj)]),
                       ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                       ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(cmd,capture_output=True,text=True,check=True,timeout=30)
        (out/f'storage.{suffix}').write_text(q.stdout)

    app=out/'storage.app';facts=out/'storage.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=json.loads(facts.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls

    negatives={}
    if not a.installed:
        for name in ('multiple-alternatives','wrong-payload'):
            refusal=out/f'{name}.obj';diag=out/f'{name}.diagnostics.json'
            actual(name,[*flags,f'--diagnostic-facts={diag}','-c',fixtures/f'{name}.cpp','-o',refusal],1)
            assert not refusal.exists()
            report=json.loads(diag.read_text());assert report['complete'] and not report['accepted']
            assert any(Path(x['location']['file']).name==name+'.cpp' and
                       any(word in x['message'].lower() for word in ('initializer','initializ','designator','union','member','convert','conversion','aggregate','viable','matching'))
                       for x in report['diagnostics']),report
            negatives[name]=report
    assert all(Path(f).read_bytes()==b for f,b in retained_bytes.items())
    receipt={'status':'actual-native-ordinary-expected-storage-pass','actions':actions,
             'retainedCompileAction':retained_compile,'retainedCompileReceipt':str(material) if retained_compile else None,
             'retainedCompileReplayed':False,'retainedFilesUnchanged':True if retained_compile else None,
             'actualLowirWholeComplete':actual_facts['complete'],'actualLowirUnsupportedStages':unsupported,
             'actualTypedFieldChains':field_chain,
             'dependencies':d,'actualLayouts':layout,'layoutSymbol':symbol,
             'retainedPriorSharedLayouts':{k:prior_layout[k] for k in PRIOR_SHARED},
             'actualLocalMixedShapeFacts':mixed_facts[0],
             'actualNegativeDiagnostics':negatives,'actualTargetSyscalls':calls,'linkProof':proof,
             'strictExpectedStorageProved':False,'expectedReturnAbiProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_EXPECTED_STORAGE_ORDINARY_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
