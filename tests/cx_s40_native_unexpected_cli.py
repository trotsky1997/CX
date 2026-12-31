#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinary Native unexpected owner, ctor/getter and physical observation."""
import argparse
import json
import os
import re
import struct
import subprocess
import time
from pathlib import Path

CTOR='_ZNSt10unexpectedIN4cxrt13DispatchErrorEEC1ERKS1_'
GETTER='_ZNKRSt10unexpectedIN4cxrt13DispatchErrorEE5errorEv'
LAYOUT=('ownerBytes','ownerAlignment','recordBytes','recordAlignment')


def actual_layout(obj,symbols):
    data=obj.read_bytes()
    assert data[:6]==b'\x7fELF\x02\x01' and struct.unpack_from('<H',data,16)[0]==1
    candidates=[line.split() for line in symbols.splitlines()
                if line.split() and line.split()[-1]=='cxrt_unexpected_layout']
    assert len(candidates)==1,candidates
    sym=candidates[0]
    assert sym[2]=='32' and sym[3]=='OBJECT' and sym[6].isdigit(),sym
    value=int(sym[1],16);index=int(sym[6]);size=int(sym[2])
    shoff=struct.unpack_from('<Q',data,40)[0];entsize,num=struct.unpack_from('<HH',data,58)
    assert entsize==64 and 0<index<num and shoff+entsize*num<=len(data)
    section=shoff+entsize*index
    assert struct.unpack_from('<I',data,section+4)[0]==1
    offset,extent=struct.unpack_from('<QQ',data,section+24)
    assert offset+extent<=len(data) and value<=extent and size<=extent-value
    values=struct.unpack_from('<4Q',data,offset+value)
    assert all(x>0 and y>0 and x%y==0 for x,y in zip(values[::2],values[1::2])),values
    # This checks actual one-field owner layout, not a guessed padding
    # initialization or a proof of representation-copy safety.
    assert values[:2]==values[2:],values
    return dict(zip(LAYOUT,values)),sym


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true',help='matching selected positive only')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixtures=cx/'tests/fixtures/s40-native-unexpected'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_unexpected.hpp').resolve(strict=True)
    alternative=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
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
        fs=list(out.glob(prefix.name+'.*'));raw='\n'.join(f.read_text(errors='replace') for f in fs)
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

    obj=out/'unexpected.obj';dep=out/'unexpected.dependencies.json';diag=out/'unexpected.diagnostics.json'
    typed=out/'unexpected.typed.json';lf=out/'unexpected.compile-facts.json'
    q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           f'--typed-facts={typed}',f'--emit-compile-facts={lf}',
                           '-c',fixtures/'main.cpp','-o',obj],0)
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted']
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {owned,alternative,frame/'dispatch_error.hpp'}<=paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(frame)
               or x.is_relative_to(fixtures) or (not a.installed and x.is_relative_to(source)) for x in paths),paths
    assert not any(x.name in ('expected','native_expected.hpp','native_expected_primary.hpp','native_expected_storage.hpp') for x in paths)
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    # If this actual compiler build disables telemetry, do not invent MIR
    # counters; the actual machine bytes and LowIR facts are still retained.
    (out/'unexpected.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))

    t=json.loads(typed.read_text())
    assert t['accepted'] and t['safety']=='ordinary-native'
    assert Path(t['source']).resolve()==fixtures/'main.cpp'
    f=json.loads(lf.read_text())
    assert f['factsSchema']=='cxc.lowir-facts.v1' and f['ok'] and f['loweringDevice']=='cpu' and f['requested']=='cpu'
    functions={x['objectName']:x for x in f['functions']}
    local=[x for x in f['functions'] if x['name']=='local_unexpected_shape']
    assert len(local)==1 and CTOR in functions and GETTER in functions
    selected_facts={'local':local[0],'constructor':functions[CTOR],'constGetter':functions[GETTER]}
    for role,fn in selected_facts.items():
        for key in ('cfg','useDef','pointerOrigins'):
            fact=fn[key]
            assert fact['status']=='computed' and fact['completed'] and fact['device']=='cpu' and not fact['fallback'],(role,key,fact)
    unsupported=[{'function':fn['name'],'stage':key,'fact':v}
                 for fn in f['functions'] for key,v in fn.items() if isinstance(v,dict) and v.get('status')=='unsupported']
    entities={e['id']:e for e in t['entities']};types={x['id']:x for x in t['types']}
    lines=(fixtures/'main.cpp').read_text().splitlines()
    first=next(i for i,x in enumerate(lines,1) if x.startswith('static bool local_unexpected_shape'))
    last=next(i for i,x in enumerate(lines,1) if i>first and x=='}')
    typed_local=[]
    for e in t['expressions']:
        if not first<=e.get('line',0)<=last or Path(e['file']).resolve()!=fixtures/'main.cpp' or e.get('entityId') is None:
            continue
        ent=entities[e['entityId']];ty=types[e['typeId']]
        typed_local.append({'expression':e,'entity':ent,'type':ty})
    assert any(x['entity']['name']=='kind' and x['type']['kind']=='enum' for x in typed_local)
    assert any(x['entity']['name']=='index' and x['type']['fundamental']=='unsigned long int' for x in typed_local)
    assert sum(x['entity']['name']=='error' and x['expression'].get('directCall',False) for x in typed_local)>=2
    (out/'unexpected.local-observed-facts.json').write_text(json.dumps({
        'actualLowirWholeComplete':f['complete'],'actualLowirUnsupportedStages':unsupported,
        'actualSelectedFunctionFacts':selected_facts,'actualLocalTypedExpressions':typed_local},indent=2))

    symbols=observer('unexpected.symbols.txt',['/usr/bin/readelf','-Ws',str(obj)])
    relocs=observer('unexpected.relocations.txt',['/usr/bin/readelf','-Wr',str(obj)])
    machine=observer('unexpected.machine.txt',['/usr/bin/objdump','-dr',str(obj)])
    observer('unexpected.nm.txt',['/usr/bin/nm','-C',str(obj)])
    layout,symbol=actual_layout(obj,symbols)
    edges={}
    for role,name in (('constructor',CTOR),('constGetter',GETTER)):
        syms=[line.split() for line in symbols.splitlines() if line.split() and line.split()[-1]==name]
        assert len(syms)==1 and syms[0][3]=='FUNC' and syms[0][6].isdigit(),syms
        bound=[line for line in relocs.splitlines() if 'R_X86_64_' in line and name in line]
        assert bound,(role,relocs)
        text=machine.splitlines()
        start=next(i for i,line in enumerate(text) if line.endswith(f'<{name}>:'))
        end=start+1
        while end<len(text) and text[end].strip():end+=1
        block=text[start:end];assert len(block)>1,block
        edges[role]={'symbol':syms[0],'relocationEdges':bound,'actualMachineBlock':block}
    (out/'unexpected.layout.json').write_text(json.dumps({'actualLayout':layout,'symbol':symbol},indent=2))

    app=out/'unexpected.app';link=out/'unexpected.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in calls),calls

    negatives={}
    if not a.installed:
        for label in ('no-default','wrong-payload'):
            refused=out/f'{label}.obj';diagnostics=out/f'{label}.diagnostics.json'
            actual(label,[*flags,f'--diagnostic-facts={diagnostics}','-c',fixtures/f'{label}.cpp','-o',refused],1)
            assert not refused.exists()
            report=json.loads(diagnostics.read_text())
            assert report['complete'] and not report['accepted']
            assert any(Path(x['location']['file']).name==label+'.cpp' and
                       any(w in x['message'].lower() for w in ('viable','matching','constructor','default','conversion'))
                       for x in report['diagnostics']),report
            negatives[label]=report
    receipt={'status':'actual-native-ordinary-unexpected-owner-pass','actions':actions,'dependencies':d,
             'actualLayout':layout,'layoutSymbol':symbol,'actualMachineEdges':edges,
             'actualLowirWholeComplete':f['complete'],'actualLowirUnsupportedStages':unsupported,
             'actualSelectedFunctionFacts':selected_facts,'actualLocalTypedExpressions':typed_local,
             'actualMirTelemetryAvailable':bool(telemetry),'actualMirTelemetry':telemetry,
             'actualTargetSyscalls':calls,'negative':negatives,'linkProof':proof,
             'strictPaddedRecordCopyProved':False,'strictUnexpectedOwnershipProved':False,
             'strictExpectedRuntimeProved':False,'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_UNEXPECTED_ORDINARY_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
