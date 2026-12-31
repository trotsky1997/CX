#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected SDK canonical ordered runtime component predicate."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path

EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\("([^"]+)".*\)\s+=\s+0$')
MAP=re.compile(r'^\d+\.\d+\s+mmap\([^,]*,\s*(\d+),.*\)\s+=\s+(.*)$')
UNMAP=re.compile(r'^\d+\.\d+\s+munmap\((0x[0-9a-fA-F]+),\s*(\d+)\)\s+=\s+0$')
CALL=re.compile(r'(?m)^\d+\.\d+\s+(\w+)\(')
def actual_mappings(raw):
    maps=[];releases=[];live={}
    for line in raw.splitlines():
        m=MAP.match(line)
        if m:
            extent=int(m[1]);result=m[2]
            assert result.startswith('0x'),line
            address=int(result.split()[0],16)
            assert address not in live,(line,live)
            live[address]=extent
            maps.append({'address':address,'bytes':extent,'raw':line})
            continue
        u=UNMAP.match(line)
        if u:
            address=int(u[1],16);extent=int(u[2])
            assert live.pop(address,None)==extent,(line,live)
            releases.append({'address':address,'bytes':extent,'raw':line})
    assert not live,live
    assert sum(x['bytes'] for x in maps)==sum(x['bytes'] for x in releases)
    return {'successfulMappings':maps,'releases':releases,
            'mappedBytes':sum(x['bytes'] for x in maps),
            'releasedBytes':sum(x['bytes'] for x in releases)}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--resume-from',type=Path)
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-runtime-component-order'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    headers=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    strings=sdk/'sysroot/usr/lib/cxc/freestanding-string/include'
    actual_source=(cx/'src/native_sdk_discovery.hpp').resolve(strict=True)
    text=actual_source.read_text()
    exact='if(runtime && !native_selected_runtime_components_match(selected))return {};'
    assert text.count(exact)==1 and 'selected!=native_selected_runtime_components()' not in text
    owner=(cx/'src/native_runtime_components.hpp').resolve(strict=True)
    obligation=(cx/'src/native_runtime_obligation.hpp').resolve(strict=True)
    assert obligation.read_text().count('#include "native_runtime_components.hpp"')==1
    assert 'inline const Strings& native_selected_runtime_components()' not in obligation.read_text()
    assert owner.read_text().count('static const std::vector<std::string> result=')==1
    assert owner.read_text().count('if(selected.size()!=expected.size())return false;')==1
    (out/'actual-runtime-component-expression.txt').write_text(exact+'\n'+owner.read_text())
    memory=sdk/'sysroot/usr/lib/cxc/freestanding-memory/include'
    vector=sdk/'sysroot/usr/lib/cxc/freestanding-vector/include'
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0','-I',cx/'src']
    actions=[]
    retained=a.resume_from.resolve(strict=True) if a.resume_from else None
    if retained:
        actions=json.loads((retained/'actual-actions.json').read_text())
        assert [(x['label'],x['rc']) for x in actions]==[('positive',0),('link',0),('target',42)],actions
        assert actions[0]['argv'][:len(flags)]==list(map(str,flags))
        assert actions[1]['argv'][:len(flags)]==list(map(str,flags))
        assert actions[0]['argv'][-3:]==[str(fixtures/'main.cpp'),'-o',str(retained/'runtime-component-order.obj')]
        assert actions[2]['argv']==[str(retained/'runtime-component-order.app')]
        (out/'retained-positive.json').write_text(json.dumps({'source':str(retained),'actions':actions},indent=2))


    def actual(label,argv,expected,exec_paths=None,target=False):
        prefix=out/f'{label}.trace'
        calls=('execve,execveat,connect,open,openat,read,write,close,mmap,munmap,mremap,mprotect,brk,'
               'clone,clone3,futex,prlimit64,setrlimit,exit,exit_group')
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
        traces=[f.read_text(errors='replace') for f in fs]
        exec_records=[(m.group(1),m.group(2)) for raw in traces for m in EXEC.finditer(raw)]
        exec_records.sort()
        execs=[path for _,path in exec_records]
        row={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,'rc':q.returncode,
             'elapsedNs':time.monotonic_ns()-before,'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        expected_paths=exec_paths if exec_paths is not None else [argv[0]]
        assert [Path(path).resolve() for path in execs]==[Path(path).resolve() for path in expected_paths],execs
        assert not any(re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw) for raw in traces)
        assert q.returncode==expected,(label,q.stderr)
        if not target:return q,''
        # Target's actual static process trace starts at the successful
        # target exec. The control wrapper's dynamic loader and mappings
        # are not miscounted as actual container allocations.
        relevant=[raw for raw in traces if any(Path(m[2]).resolve()==Path(expected_paths[-1]).resolve() for m in EXEC.finditer(raw))]
        assert len(relevant)==1,relevant
        raw=relevant[0]
        entry=[m for m in EXEC.finditer(raw) if Path(m[2]).resolve()==Path(expected_paths[-1]).resolve()]
        assert len(entry)==1
        target_raw=raw[entry[0].start():]
        (out/f'{label}.target-only.trace').write_text(target_raw)
        assert not any(n in ('open','openat','read','write','connect','clone','clone3') for n in CALL.findall(target_raw)),target_raw
        assert not q.stdout and not q.stderr
        return q,target_raw

    if retained:
        obj=retained/'runtime-component-order.obj'
        assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
        d=json.loads((retained/'runtime-component-order.dependencies.json').read_text())
        assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
        assert json.loads((retained/'runtime-component-order.diagnostics.json').read_text())['accepted']
        assert json.loads((retained/'runtime-component-order.typed.json').read_text())['accepted']
        paths={Path(i['path']).resolve() for i in d['inputs']}
        assert {(strings/'string').resolve(),(strings/'cx/native_char_string.hpp').resolve(),
                (vector/'vector').resolve(),(vector/'cx/native_vector.hpp').resolve(),owner}<=paths
        assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures) or x==owner for x in paths)
        telemetry=json.loads((retained/'runtime-component-order.telemetry.json').read_text())['counters']
        proof=json.loads((retained/'runtime-component-order.link.json').read_text())['proof']
        assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
        assert proof['executableBytes']==(retained/'runtime-component-order.app').stat().st_size
        assert (retained/'target.stdout').read_bytes()==b'' and (retained/'target.stderr').read_bytes()==b''
        raw=(retained/'target.target-only.trace').read_text()
        normal=actual_mappings(raw)
        assert normal==json.loads((retained/'normal-mappings.json').read_text())
        machine=(retained/'runtime-component-order.machine.txt').read_text()
        (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    else:
        obj=out/'runtime-component-order.obj';dep=out/'runtime-component-order.dependencies.json';diag=out/'runtime-component-order.diagnostics.json'
        typed=out/'runtime-component-order.typed.json'
        q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                               f'--typed-facts={typed}','-c',fixtures/'main.cpp','-o',obj],0)
        assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
        d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
        assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
        paths={Path(i['path']).resolve() for i in d['inputs']}
        assert {(strings/'string').resolve(),(strings/'cx/native_char_string.hpp').resolve(),(vector/'vector').resolve(),(vector/'cx/native_vector.hpp').resolve(),owner}<=paths,paths
        assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures) or x==owner for x in paths),paths
        telemetry={}
        for line in q.stderr.decode(errors='replace').splitlines():
            if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
                assert not telemetry,line
                telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
        if telemetry:
            assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
        (out/'runtime-component-order.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
        for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                               ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                               ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                               ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
            q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
            (out/f'runtime-component-order.{suffix}').write_text(q.stdout)

        app=out/'runtime-component-order.app';link=out/'runtime-component-order.link.json'
        actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
        proof=json.loads(link.read_text())['proof']
        assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
        q,raw=actual('target',[app],42,target=True)
        normal=actual_mappings(raw)
        (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
        machine=(out/'runtime-component-order.machine.txt').read_text()
    # Actual source-defined capacities: the 16 initializer-list temporary owners
    # and 16 canonical copies use 16-or-32 growth; 16 elements and 17 reserved
    # independent elements occupy 640/680 bytes; 17 independent reserves use 65.
    names=['core','freestanding-errno','freestanding-stdio','freestanding-headers',
           'freestanding-cstdlib','freestanding-output','freestanding-string','freestanding-functional',
           'freestanding-vector','freestanding-platform','freestanding-process','freestanding-memory',
           'freestanding-stdexcept','freestanding-worker','freestanding-system-error','freestanding-fs-paths']
    canonical=[(17 if len(n)<=16 else 33) for n in names]
    extents=canonical+[640]+canonical+[680]+[65]*17
    observed=[m['bytes'] for m in normal['successfulMappings']]
    assert len(observed)==52==len(normal['releases']),normal
    overhead=observed[0]-canonical[0]
    assert 0<=overhead<=64
    # Internal selected runtime exit registration allocates a 24-byte process
    # node rounded to32 plus its separate mapped allocator header16. Do not count this
    # as a selected SDK owner (overhead39): exactly one 48-byte exit node.
    expected=[n+overhead for n in canonical+[640]+canonical]+[48]+[n+overhead for n in [680]+[65]*17]
    assert observed==expected,normal
    registration=normal['successfulMappings'][33]
    assert normal['releases'][-1]['address']==registration['address']
    assert normal['releases'][-1]['bytes']==registration['bytes']==48
    assert 'FUTEX_WAKE_PRIVATE' in raw
    destructor='@__cppgm_local_static_destructor____local_static__cx__native_selected_runtime_components__decl0__result'
    assert machine.count('R_X86_64_PC32\t'+destructor+'-0x4')==1
    assert machine.count('R_X86_64_PLT32\tatexit-0x4')==1
    assert machine.index('R_X86_64_PC32\t'+destructor+'-0x4')<machine.index('R_X86_64_PLT32\tatexit-0x4')<machine.index('R_X86_64_PLT32\t__cxa_guard_release-0x4')
    (out/'exit-registration.json').write_text(json.dumps({'selectedSdkOwnerPayloads':extents,
        'nativeExitRegistrationMapping':registration,'releasedLast':True,'actualSdkAllocationOverhead':overhead},indent=2))
    negative={}
    label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
    actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
    report=[json.loads(x) for x in safety.read_text().splitlines() if x]
    assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
    assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
    negative[label]=report
    receipt={'status':'actual-native-ordinary-runtime-component-order-pass','actions':actions,'dependencies':d,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'negative':negative,'linkProof':proof,
             'targetCheckedCanonicalEntries':16,'targetCheckedAccepted':54,'targetCheckedRejected':53,
             'targetCheckedOwnerIdentityAndBytes':True,'targetCheckedAllocationPayloads':extents,
             'actualAllocationOverheadBytes':overhead,'nativeExitRegistrationMapping':registration,'retainedPositiveSource':str(retained) if retained else None,
             'strictGenericOwnershipProved':False,'fullStandardTraits':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_RUNTIME_COMPONENT_ORDER_ORDINARY_ACTUAL_PASS',flush=True)

if __name__=='__main__':
    main()
