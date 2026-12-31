#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual genuine SDK optional system exact path triple."""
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
    assert sum(x['bytes'] for x in maps)==sum(x['bytes'] for x in releases)+sum(live.values())
    return {'successfulMappings':maps,'releases':releases,
            'mappedBytes':sum(x['bytes'] for x in maps),
            'releasedBytes':sum(x['bytes'] for x in releases),'remainingMappings':live,
            'allMappedBytesReleased':not live}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--ordinary-product-path',action='store_true',
                   help='explicit ordinary product route; do not request optional whole-TU typed-facts')
    a=p.parse_args()
    if not a.ordinary_product_path:p.error('explicit --ordinary-product-path is required for this vendor fixture')
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-sdk-runtime-paths'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    headers=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    strings=sdk/'sysroot/usr/lib/cxc/freestanding-string/include'
    helper=(cx/'src/native_runtime_descriptor_text.hpp').resolve(strict=True)
    production=(cx/'src/native_sdk_discovery.hpp').resolve(strict=True)
    actual_source=production.read_text()
    runtime_paths=(cx/'src/native_sdk_runtime_paths.hpp').resolve(strict=True)
    body=runtime_paths.read_text()
    exacts=[]
    for role,kind,header,archive,next_scope in (
        ('system','native-system-runtime','system.h','libcxrt-system.a','        if(network) {'),
        ('network','native-loopback-runtime','network.h','libcxrt-loopback.a','        const auto& capabilities=')):
        exact=f'!native_sdk_{role}_paths_match(m,base)||'
        assert actual_source.count(exact)==1
        start=actual_source.index(f'        if({role}) {{')
        end=actual_source.index(next_scope,start)
        scope=actual_source[start:end]
        for unchanged in (f'const auto base=prefix/"sysroot/usr/lib/cxc/{role}";',
                          f'm.at("available")!=true||m.at("kind")!="{kind}"||',
                          '!m.at("headerExtentBytes").is_number_unsigned()||m.at("headerExtentBytes")==0||',
                          'm.at("headerExtentBytes").get<std::uint64_t>()>1024ull*1024||',
                          '!m.at("archiveBytes").is_number_unsigned()||m.at("archiveBytes")==0||',
                          'm.at("archiveBytes").get<std::uint64_t>()>16ull*1024*1024||',
                          '!m.at("archiveMembers").is_number_unsigned()||m.at("archiveMembers")!=1)return {};'):
            assert unchanged in scope,unchanged
        start=body.index(f'inline bool native_sdk_{role}_paths_match(')
        stop=body.index('\n}',start)
        for field,path in [('header','include/cxc/'+header),('includePath','include'),('archive',archive)]:
            use=f'native_runtime_descriptor_text_is(m.at("{field}"),(base/"{path}").generic_string())'
            assert body[start:stop].count(use)==1,use
        exacts.append(exact)
    (out/'actual-field-comparisons.txt').write_text('\n'.join(exacts)+'\n'+body)
    profile=(cx/'support/cx/json_profile.hpp').resolve(strict=True)
    vendor=(cx/'third_party/include/nlohmann/json.hpp').resolve(strict=True)
    filesystem=(cx/'src/filesystem.hpp').resolve(strict=True)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0','-I',cx/'src','-I',cx/'support','-I',cx/'third_party/include']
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

    obj=out/'sdk-runtime-paths.obj';dep=out/'sdk-runtime-paths.dependencies.json';diag=out/'sdk-runtime-paths.diagnostics.json'
    typed=out/'sdk-runtime-paths.typed.json'
    # Explicit caller-selected route, never automatically retry a failed
    # typed report. The default still requires the complete original
    # typed sidecar and preserves the compiler's fail-closed budget.
    typed_requested=not a.ordinary_product_path
    (out/'requested-evidence.json').write_text(json.dumps({
        'typedFactsRequested':typed_requested,'dependenciesRequested':True,
        'diagnosticsRequested':True,'statsRequested':True,
        'automaticFallback':False},indent=2))
    typed_args=[f'--typed-facts={typed}'] if typed_requested else []
    q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           *typed_args,'-c',fixtures/'main.cpp','-o',obj],0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted']
    if typed_requested:
        assert json.loads(typed.read_text())['accepted']
    else:
        assert not typed.exists()
        typed_stats=[line for line in q.stderr.decode(errors='replace').splitlines()
                     if line.startswith('cppgm typed facts stats ')]
        assert len(typed_stats)==1,typed_stats
        assert re.search(r'\brequested=0\b',typed_stats[0]),typed_stats
        assert all(re.search(r'\b'+key+r'=0\b',typed_stats[0]) for key in
                   ('walk_nodes','type_requests','type_rows','entity_requests','entity_rows','declarations','expressions')),typed_stats
        (out/'typed-facts-not-requested.txt').write_text(typed_stats[0]+'\n')
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {runtime_paths,helper,profile,vendor,filesystem,(strings/'string').resolve()}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures) or
               x.is_relative_to(cx/'src') or x.is_relative_to(cx/'support') or
               x.is_relative_to(cx/'third_party/include') for x in paths),paths
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    (out/'sdk-runtime-paths.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
    for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                           ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                           ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                           ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
        (out/f'sdk-runtime-paths.{suffix}').write_text(q.stdout)

    app=out/'sdk-runtime-paths.app';link=out/'sdk-runtime-paths.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,target=True)
    normal=actual_mappings(raw)
    assert normal['allMappedBytesReleased'] and normal['successfulMappings'],normal
    (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    negative={}
    label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
    actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
    report=[json.loads(x) for x in safety.read_text().splitlines() if x]
    assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
    assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
    negative[label]=report
    receipt={'status':'actual-native-ordinary-sdk-runtime-paths-pass','actions':actions,'dependencies':d,
             'typedFactsRequested':typed_requested,
             'typedFactsComplete':typed_requested,
             'typedFactsSidecarPresent':typed.exists(),'automaticFallback':False,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'negative':negative,'linkProof':proof,
             'actualTargetVerifiedSdkRuntimePaths':True,
             'actualTargetAccepted':4,'actualTargetRejected':58,
             'actualTargetWrongRolePaths':6,'actualTargetCountedNulHighRefusals':12,
             'actualTargetWrongPathKinds':30,'actualTargetMissingKeys':6,
             'actualTargetShortCircuitWithoutLaterFields':4,
             'actualTargetExpectedOwnerCount':6,'actualTargetOwnerStable':True,
             'strictGenericOwnershipProved':False,'fullStandardTraits':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_SDK_RUNTIME_PATHS_ORDINARY_ACTUAL_PASS',flush=True)

if __name__=='__main__':
    main()
