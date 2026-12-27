#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected owning-char replacement and task-local failure."""
import argparse
import json
import os
import re
import subprocess
import resource
import signal
import time
from pathlib import Path

EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\("([^"]+)".*\)\s+=\s+0$')
MAP=re.compile(r'^\d+\.\d+\s+mmap\([^,]*,\s*(\d+),.*\)\s+=\s+(.*)$')
UNMAP=re.compile(r'^\d+\.\d+\s+munmap\((0x[0-9a-fA-F]+),\s*(\d+)\)\s+=\s+0$')
CALL=re.compile(r'(?m)^\d+\.\d+\s+(\w+)\(')
LIMIT=16*1024*1024
FAILED_REQUEST=16*1024*1024


def actual_mappings(raw,normal=False,failure=False):
    maps=[];releases=[];failed=[];live={}
    for line in raw.splitlines():
        m=MAP.match(line)
        if m:
            extent=int(m[1]);result=m[2]
            if result.startswith('0x'):
                address=int(result.split()[0],16)
                assert address not in live,(line,live)
                live[address]=extent
                maps.append({'address':address,'bytes':extent,'raw':line})
            else:
                failed.append({'bytes':extent,'result':result,'raw':line})
            continue
        u=UNMAP.match(line)
        if u:
            address=int(u[1],16);extent=int(u[2])
            assert live.pop(address,None)==extent,(line,live)
            releases.append({'address':address,'bytes':extent,'raw':line})
    assert not live,live
    assert sum(x['bytes'] for x in maps)==sum(x['bytes'] for x in releases)
    allocation_caps=None
    if normal:
        # Exact construction/reserve/growth sequence; no in-capacity
        # search/replace allocations. Physical allocator overhead observed.
        allocation_caps=[16,64,16,16,16,32,64,16,16,16,16,16,8,16,16]
        assert len(maps)==len(allocation_caps),maps
        overhead=maps[0]['bytes']-allocation_caps[0]
        assert 1<=overhead<=64 and [m['bytes'] for m in maps]==[n+overhead for n in allocation_caps],maps
        assert not failed,failed
    if failure:
        requests=[x for x in failed if FAILED_REQUEST<=x['bytes']<=FAILED_REQUEST+64 and 'ENOMEM' in x['result']]
        assert len(requests)==1,failed
        assert not any(x['bytes']>=FAILED_REQUEST for x in maps),maps
    return {'successfulMappings':maps,'releases':releases,'failedMappings':failed,
            'mappedBytes':sum(x['bytes'] for x in maps),'releasedBytes':sum(x['bytes'] for x in releases),
            'normalOwnerCapacities':allocation_caps}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--installed',action='store_true',help='matching refreshed selected positive only')
    a=p.parse_args()
    # Process-local, inherited by bounded tracees; no core file on trap.
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-char-string-replace'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-string/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if a.installed else source).resolve(strict=True)
    owned=(headers/'cx/native_char_string.hpp').resolve(strict=True)
    generic=(headers/'cx/owned_char_storage.hpp').resolve(strict=True)
    wrapper=(selected/'string').resolve(strict=True)
    prlimit=Path('/usr/bin/prlimit').resolve(strict=True) if not a.installed else None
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
        if expected==-signal.SIGILL:
            assert q.returncode in (-signal.SIGILL,128+signal.SIGILL) and any('SIGILL' in x for x in traces),(label,q.returncode,traces)
        else:assert q.returncode==expected,(label,q.stderr)
        if not target:return q,''
        # Target's actual static process trace starts at the successful
        # target exec. The control wrapper's dynamic loader and mappings
        # are not miscounted as actual container allocations.
        relevant=[raw for raw in traces if any(Path(m[2]).resolve()==Path(expected_paths[-1]).resolve() for m in EXEC.finditer(raw))]
        assert len(relevant)==1,relevant
        raw=relevant[0]
        entry=[m for m in EXEC.finditer(raw) if Path(m[2]).resolve()==Path(expected_paths[-1]).resolve()]
        assert len(entry)==1
        if len(expected_paths)==2:
            controls=raw[:entry[0].start()]
            actual_limits=[line for line in controls.splitlines() if
                           ('prlimit64(' in line or 'setrlimit(' in line) and 'RLIMIT_AS' in line and
                           re.search(r'=\s+0$',line)]
            assert actual_limits,controls
            (out/f'{label}.actual-limit.txt').write_text('\n'.join(actual_limits)+'\n')
        target_raw=raw[entry[0].start():]
        (out/f'{label}.target-only.trace').write_text(target_raw)
        assert not any(n in ('open','openat','read','write','connect','clone','clone3') for n in CALL.findall(target_raw)),target_raw
        assert not q.stdout and not q.stderr
        return q,target_raw

    obj=out/'char-string-replace.obj';dep=out/'char-string-replace.dependencies.json';diag=out/'char-string-replace.diagnostics.json'
    typed=out/'char-string-replace.typed.json'
    q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           f'--typed-facts={typed}','-c',fixtures/'main.cpp','-o',obj],0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {wrapper,generic,owned}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures)
               or (not a.installed and x.is_relative_to(source)) for x in paths),paths
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    (out/'char-string-replace.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
    for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                           ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                           ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                           ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
        (out/f'char-string-replace.{suffix}').write_text(q.stdout)

    app=out/'char-string-replace.app';link=out/'char-string-replace.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,target=True)
    normal=actual_mappings(raw,normal=True)
    (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    negative={};failure=None
    if not a.installed:
        # The true kernel limit is local to this child. The normal
        # target is not repeated; this argv selects only failure path.
        q,raw=actual('allocation-failure',[prlimit,f'--as={LIMIT}:{LIMIT}','--',app,'failure'],
                     42,exec_paths=[prlimit,app],target=True)
        failure=actual_mappings(raw,failure=True)
        (out/'failure-mappings.json').write_text(json.dumps(failure,indent=2))
        q,trap=actual('invalid-position',[app,'trap','position'],-signal.SIGILL,target=True)
        assert 'SIGILL' in trap and not any(n in ('mmap','munmap') for n in CALL.findall(trap)),trap
        for label in ('no-view',):
            rejected=out/f'{label}.obj';diagnostics=out/f'{label}.diagnostics.json'
            actual(label,[*flags,f'--diagnostic-facts={diagnostics}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
            assert not rejected.exists()
            report=json.loads(diagnostics.read_text())
            assert report['complete'] and not report['accepted']
            assert any(Path(x['location']['file']).name==label+'.cpp' and
                       any(w in x['message'].lower() for w in ('no viable','no matching','invalid conversion','cannot convert'))
                       for x in report['diagnostics']),report
            loc=report['diagnostics'][0]['location']
            line=(fixtures/f'{label}.cpp').read_text().splitlines()[loc['line']-1]
            start=line.index('s.replace(0,1,v)')+1
            assert Path(loc['file']).resolve()==(fixtures/f'{label}.cpp').resolve() and start<=loc['column']<start+len('s.replace'),report
            negative[label]=report
        label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
        actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
        report=[json.loads(x) for x in safety.read_text().splitlines() if x]
        assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
        assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
        negative[label]=report
    receipt={'status':'actual-native-ordinary-char-string-replace-pass','actions':actions,'dependencies':d,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'actualFailureMappings':failure,'negative':negative,'linkProof':proof,
             'actualTargetEscapeUnescapeReplacements':8,'actualTargetSelfAliasInCapacityAndGrowth':True,
             'actualTargetBoundedOwnerRefusals':2,'actualTargetPublicAllocationRefusal':bool(failure),
             'fullStandardStringExceptionContract':False,'strictGenericOwnershipProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_CHAR_STRING_REPLACE_ORDINARY_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
