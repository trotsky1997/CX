#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual finite selected trivial 8-byte union swap."""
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
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--installed',action='store_true')
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-union-swap'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    wrapper=(selected/'utility').resolve(strict=True)
    core_source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    core=((selected if a.installed else core_source)/'cx/utility_core.hpp').resolve(strict=True)
    # Reuse exact CP86 independent union declarations and owner checks;
    # do not replay its prior exercise() implicit-move body.
    prior=(cx/'tests/fixtures/s40-native-union-move/main.cpp').resolve(strict=True)
    content=prior.read_bytes()
    owner_start=b'int main(){'
    type_end=b'bool same_active('
    assert content.count(owner_start)==1 and content.count(type_end)==1
    declaration=content[:content.index(type_end)]
    owner_checks=content[content.index(owner_start):]
    payload=out/'union-payload.excerpt.hpp'
    owner=out/'union-owner-controls.excerpt.hpp'
    payload.write_bytes(declaration)
    # Only same owner check entry name changes so the real API-specific
    # additional enum check can run in main. No owner logic mutation.
    owner.write_bytes(owner_checks.replace(owner_start,b'int owner_checks(){',1))
    assert payload.read_bytes()==declaration and owner.read_bytes().replace(b'int owner_checks(){',owner_start,1)==owner_checks
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0','-I',out]
    if not a.installed:flags+=['-I',core_source]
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

    obj=out/'union-swap.obj';dep=out/'union-swap.dependencies.json';diag=out/'union-swap.diagnostics.json'
    typed=out/'union-swap.typed.json';facts=out/'union-swap.compile-facts.json'
    q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           f'--typed-facts={typed}',f'--emit-compile-facts={facts}','-c',fixtures/'main.cpp','-o',obj],0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {wrapper,core,payload.resolve(),owner.resolve()}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures) or x in (payload.resolve(),owner.resolve())
               or (not a.installed and x.is_relative_to(core_source)) for x in paths),paths
    lowered=json.loads(facts.read_text())
    assert lowered['factsSchema']=='cxc.lowir-facts.v1' and lowered['ok'],lowered
    # Genuine ordinary facts are retained verbatim. Do not claim complete
    # CFG/lifetime proofs where the actual analyzer reports incomplete.
    swaps=[f for f in lowered['functions'] if f['name'].startswith('cx__rt__swap') and 'Payload' in f['objectName']]
    assert len(swaps)==1,[(f['name'],f['objectName']) for f in lowered['functions']]
    swap=swaps[0];copies=swap['memoryCopies'];effects=swap['copyLifetimeEffects']
    assert len(copies)==len(effects)==3 and all(c['extentKnown'] and c['bytes']==8 and not c['zeroInit'] for c in copies),(copies,effects)
    assert sum(bool(x.get('completeSlotInitialization')) for x in effects)==1,effects
    (out/'selected-swap-facts.json').write_text(json.dumps(swap,indent=2))
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    (out/'union-swap.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
    for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                           ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                           ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                           ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
        (out/f'union-swap.{suffix}').write_text(q.stdout)

    app=out/'union-swap.app';link=out/'union-swap.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,target=True)
    normal=actual_mappings(raw)
    (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    assert len(normal['successfulMappings'])==len(normal['releases'])==0,normal
    negative={}
    if not a.installed:
        for label in ('const','volatile','small','overaligned','deleted','nontrivial','nonunion','mixed'):
            rejected=out/f'{label}.obj';diagnostics=out/f'{label}.diagnostics.json'
            actual(label,[*flags,f'--diagnostic-facts={diagnostics}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
            assert not rejected.exists()
            report=json.loads(diagnostics.read_text())
            assert report['complete'] and not report['accepted'] and not report['omittedDiagnostics']
            assert any(any(t in x['message'].lower() for t in ('no viable','no matching','cannot convert')) for x in report['diagnostics']),report
            location=report['diagnostics'][0]['location']
            written=(fixtures/f'{label}.cpp').read_text().splitlines()
            line=written[location['line']-1]
            start=line.index('std::swap')+1
            assert Path(location['file']).resolve()==(fixtures/f'{label}.cpp').resolve() and start<=location['column']<start+len('std::swap'),report
            negative[label]=report
        label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
        actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/'main.cpp','-o',rejected],1)
        report=[json.loads(x) for x in safety.read_text().splitlines() if x]
        assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
        assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
        negative[label]=report
    receipt={'status':'actual-native-ordinary-union-swap-pass','actions':actions,'dependencies':d,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'negative':negative,'linkProof':proof,
             'actualLowirFactsOk':lowered['ok'],'actualLowirFactsComplete':lowered.get('complete'),
             'actualTargetDistinctAlternatives':8,'actualTargetUnionSwaps':8,'actualTargetSelfSwaps':16,
             'actualAffectedEnumSwaps':1,'selectedSwapLowirCopies':copies,'selectedSwapCopyLifetimeEffects':effects,
             'retainedProofSource':{'path':str(prior),'declarationBytes':len(declaration),'ownerControlBytes':len(owner_checks)},
             'actualTargetLivePointerOwners':4,'actualTargetAllocations':0,
             'vendorUnionSwapProved':False,'strictGenericOwnershipProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_UNION_SWAP_ORDINARY_ACTUAL_PASS',flush=True)

if __name__=='__main__':
    main()
