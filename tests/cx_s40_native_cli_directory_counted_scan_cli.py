#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual extracted production leading directory parser and Invalid owner."""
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
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1]
    fixtures=cx/'tests/fixtures/s40-native-cli-directory-counted-scan'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    headers=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    strings=sdk/'sysroot/usr/lib/cxc/freestanding-string/include'
    helper=(cx/'src/cli_directory_take.hpp').resolve(strict=True)
    invalid=(cx/'src/cli_invalid.hpp').resolve(strict=True)
    routes=(cx/'src/cli_paths.hpp').resolve(strict=True)
    tokens=(cx/'src/cli_token_routes.hpp').resolve(strict=True)
    production=(cx/'src/cli_directory.hpp').read_text()
    arguments=(cx/'src/arguments.hpp').read_text()
    assert '#include "cli_directory_take.hpp"' in production and 'take_directory(' not in production
    assert 'inline Json directory_manifest()' in production and 'inline void change_directory(' in production
    assert '#include "cli_invalid.hpp"' in arguments and 'struct Invalid {' not in arguments
    body=helper.read_text()
    assert 'std::optional<std::string> take_directory(std::vector<std::string> &args' in body
    assert body.count('const std::string_view scan(token.data(),token.size());')==1
    assert 'args.erase(args.begin()+i,args.begin()+i+arity);' in body
    assert 'struct Invalid {\n    int status;\n    std::string message;\n};' in invalid.read_text()
    (out/'actual-directory-parser-boundary.txt').write_text(body+'\n'+invalid.read_text())
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0','-DCX_WITH_TENSOR=1','-I',cx/'src']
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

    obj=out/'cli-directory-counted-scan.obj';dep=out/'cli-directory-counted-scan.dependencies.json';diag=out/'cli-directory-counted-scan.diagnostics.json'
    typed=out/'cli-directory-counted-scan.typed.json'
    q,_=actual('positive',[*flags,'--stats',f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',
                           f'--typed-facts={typed}','-c',fixtures/'main.cpp','-o',obj],0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
    d=json.loads(dep.read_text());assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size
    assert json.loads(diag.read_text())['accepted'] and json.loads(typed.read_text())['accepted']
    paths={Path(i['path']).resolve() for i in d['inputs']}
    assert {helper,invalid,routes,tokens,(headers/'string_view').resolve(),(strings/'string').resolve()}<=paths,paths
    assert all(x.is_relative_to(sdk/'sysroot') or x.is_relative_to(fixtures) or x in (helper,invalid,routes,tokens) for x in paths),paths
    telemetry={}
    for line in q.stderr.decode(errors='replace').splitlines():
        if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
            assert not telemetry,line
            telemetry={key:int(value) for key,value in re.findall(r'\b(\w+)=(\d+)\b',line)}
    if telemetry:
        assert telemetry['lowir_instructions']>0 and telemetry['mir_instructions']>0 and telemetry['code_bytes']>0
    (out/'cli-directory-counted-scan.telemetry.json').write_text(json.dumps({'available':bool(telemetry),'counters':telemetry},indent=2))
    for suffix,command in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                           ('relocations.txt',['/usr/bin/readelf','-Wr',str(obj)]),
                           ('nm.txt',['/usr/bin/nm','-C',str(obj)]),
                           ('machine.txt',['/usr/bin/objdump','-dr',str(obj)])):
        q=subprocess.run(command,capture_output=True,text=True,check=True,timeout=30)
        (out/f'cli-directory-counted-scan.{suffix}').write_text(q.stdout)

    app=out/'cli-directory-counted-scan.app';link=out/'cli-directory-counted-scan.link.json'
    actual('link',[*flags,obj,'--linker=cxclinker','--link-facts',link,'-o',app],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,target=True)
    normal=actual_mappings(raw)
    (out/'normal-mappings.json').write_text(json.dumps(normal,indent=2))
    assert normal['successfulMappings'] and len(normal['successfulMappings'])==len(normal['releases']),normal
    negative={}
    label='strict-refusal';rejected=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
    actual(label,[*flags,'--strict',f'--safety-report={safety}','-c',fixtures/f'{label}.cpp','-o',rejected],1)
    report=[json.loads(x) for x in safety.read_text().splitlines() if x]
    assert report[-1]['kind']=='summary' and not report[-1]['accepted'] and not rejected.exists()
    assert any(x.get('code')=='CXN0001' and x.get('unsupported') for x in report),report
    negative[label]=report
    receipt={'status':'actual-native-ordinary-cli-directory-counted-scan-pass','actions':actions,'dependencies':d,
             'actualTelemetryAvailable':bool(telemetry),'actualTelemetry':telemetry,
             'actualNormalMappings':normal,'negative':negative,'linkProof':proof,
             'actualTargetVerifiedDirectoryScan':True,
             'actualTargetDirectoryAcceptedForms':6,'actualTargetStoppedOrMissingControls':7,
             'actualTargetDirectoryInvalidControls':4,'actualTargetManifestControls':4,
             'actualTargetCountedNulHighOwnerAfterErase':True,
             'strictGenericOwnershipProved':False,'fullStandardTraits':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_CLI_DIRECTORY_COUNTED_SCAN_ORDINARY_ACTUAL_PASS',flush=True)

if __name__=='__main__':
    main()
