#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected byte vector equality and real binary tuple shape."""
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
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true',help='matching refreshed selected positive only')
    p.add_argument('--resume-from',type=Path,help='retain accepted direct positive; execute missing controls only')
    a=p.parse_args()
    if a.resume_from and a.installed:p.error('direct resume only')
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-byte-vector-equality'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-vector/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_vector.hpp').resolve(strict=True)
    packed=(headers/'cx/native_vector_bool.hpp').resolve(strict=True)
    wrapper=(selected/'vector').resolve(strict=True)
    tuple_base=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    tuple_wrapper=(tuple_base/'tuple').resolve(strict=True)
    tuple_header=((tuple_base if a.installed else source)/'cx/native_tuple.hpp').resolve(strict=True)
    # This is a source guard inventory, not evidence of runtime safety.
    # Verify every exact callable body, not just the total count.
    audit=json.loads((cx/'tests/fixtures/s40-native-vector-incomplete/guard-audit.json').read_text())
    header=owned.read_text()
    checks=(('public:\n    owner()','\n};\n\n} // namespace cx::rt::finite_vector_detail',
             'static_assert(supported<T>::value,"unsupported selected vector element lifetime");',
             'ownerPublicBodyGuards'),
            ('public:\n    using value_type=T;','\n};\n\n} // namespace std',
             'static_assert(cx::rt::finite_vector_detail::supported<T>::value,"unsupported selected Native vector element lifetime");',
             'vectorPublicBodyGuards'))
    for begin,end,guard,key in checks:
        lo=header.index(begin);hi=header.index(end,lo);part=header[lo:hi]
        found=[]
        for line in part.splitlines():
            if re.match(r'^    \S',line) and '(' in line and '{' in line and not line.lstrip().startswith(('//','template<')):
                profile,body=line.split('{',1)
                assert body.lstrip().startswith(guard),(key,profile)
                found.append(profile.strip())
        assert found==audit[key],(key,found,audit[key])
    assert header.count('static_assert(supported<T>::value,')==30
    assert header.count('static_assert(cx::rt::finite_vector_detail::supported<T>::value,')==49
    assert header.count('static_assert(element_shape<T>::value,')==1
    assert header.count('static_assert(cx::rt::finite_vector_detail::element_shape<T>::value,')==1
    assert 'owner(const owner&) = delete;' in header and 'owner& operator=(const owner&) = delete;' in header
    (out/'guard-audit.json').write_text(json.dumps(audit,indent=2))
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0']
    if not a.installed:flags+=['-I',source]
    actions=[]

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

    retained=a.resume_from.resolve(strict=True) if a.resume_from else None
    origin=retained if retained else out
    obj=origin/'byte-vector-equality.obj';dep=origin/'byte-vector-equality.dependencies.json';diag=origin/'byte-vector-equality.diagnostics.json'
    typed=origin/'byte-vector-equality.typed.json'
    argv=[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
          f'--typed-facts={typed}','-c',fixtures/'main.cpp','-o',obj]
    if retained:
        assert retained!=out and json.loads((retained/'guard-audit.json').read_text())==audit
        prior=json.loads((retained/'actual-actions.json').read_text())
        assert len(prior)==1 and prior[0]['label']=='positive',prior
        row=prior[0];assert row['rc']==0 and row['argv']==list(map(str,argv)),row
        traces=list(retained.glob('positive.trace.*'))
        assert traces and row['traceBytes']==sum(t.stat().st_size for t in traces),row
        raw=[t.read_text(errors='replace') for t in traces]
        execs=[(m[1],m[2]) for trace in raw for m in EXEC.finditer(trace)];execs.sort()
        assert [path for _,path in execs]==row['actualExecs']==[str(cxc)],row
        assert not any(call in ('connect','execveat') for trace in raw for call in CALL.findall(trace))
        actions.append({**row,'retainedReceiptDirectory':str(retained)})
        (out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        q=subprocess.CompletedProcess(row['argv'],0,(retained/'positive.stdout').read_bytes(),(retained/'positive.stderr').read_bytes())
    else:
        q,_=actual('positive',argv,0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {wrapper,owned,packed,tuple_wrapper,tuple_header}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures)
               or (not a.installed and x.is_relative_to(source)) for x in paths),paths
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    (out/'byte-vector-equality.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
    for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                           ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                           ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                           ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
        (out/f'byte-vector-equality.{suffix}').write_text(q.stdout)

    app=out/'byte-vector-equality.app';link=out/'byte-vector-equality.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,target=True)
    normal=actual_mappings(raw)
    (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    # Exactly the two explicit reserve owners; no comparison or tuple
    # allocation. Require observed equal bounded overhead on both.
    extents=[260,300]
    observed=[m['bytes'] for m in normal['successfulMappings']]
    assert len(observed)==len(extents)==len(normal['releases']),normal
    overhead=observed[0]-extents[0]
    assert 0<=overhead<=64 and observed==[n+overhead for n in extents],normal
    negative={}
    if not a.installed:
        for label in ('nonbyte','packed','ordering'):
            rejected=out/f'{label}.obj';diagnostics=out/f'{label}.diagnostics.json'
            actual(label,[*flags,f'--diagnostic-facts={diagnostics}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
            assert not rejected.exists()
            report=json.loads(diagnostics.read_text())
            assert report['complete'] and not report['accepted'] and not report['omittedDiagnostics']
            messages=[x['message'].lower() for x in report['diagnostics']]
            assert any('invalid operands to a comparison' in m or 'no viable' in m for m in messages),report
            negative[label]=report
        label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
        actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
        report=[json.loads(x) for x in safety.read_text().splitlines() if x]
        assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
        assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
        negative[label]=report
    receipt={'status':'actual-native-ordinary-byte-vector-equality-pass','actions':actions,'dependencies':d,
             'retainedReceiptDirectory':str(retained) if retained else None,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'negative':negative,'linkProof':proof,
             'targetCheckedAllByteValues':256,'targetCheckedMismatchQueries':512,
             'targetCheckedRestoredQueries':512,'targetCheckedTupleQueries':5,
             'targetCheckedDistinctReserveExtents':extents,
             'actualAllocationOverheadBytes':overhead,'targetOwnerStable':True,
             'sourceGuardAudit':audit,'strictGenericOwnershipProved':False,'fullStandardVector':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_BYTE_VECTOR_EQUALITY_ORDINARY_ACTUAL_PASS',flush=True)

if __name__=='__main__':
    main()
