#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual production alternative<T> type-only constraint gate; no expected objects."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path


def load(p):
    return json.loads(p.read_text())


def rows(p):
    return [json.loads(x) for x in p.read_text().splitlines() if x.strip()]


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    mode=p.add_mutually_exclusive_group()
    mode.add_argument('--ordinary-source',action='store_true')
    mode.add_argument('--installed',action='store_true')
    mode.add_argument('--ordinary-installed-positive',action='store_true')
    mode.add_argument('--strict-negatives-only',type=Path,help='retain exact already accepted installed positive; execute only missing negative controls')
    a=p.parse_args()
    ordinary=a.ordinary_source or a.ordinary_installed_positive
    installed=a.installed or a.ordinary_installed_positive or a.strict_negatives_only is not None
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=(cx/'src/runtime').resolve(strict=True)
    fixture=cx/'tests/fixtures/s40-native-expected-alternative'
    out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    selected=sdk/'sysroot/usr/lib/cxc/freestanding-headers/include'
    source=a.cxc_root.resolve(strict=True)/'sdk/runtime/include'
    headers=(selected if installed else source).resolve(strict=True)
    production_alt=(headers/'cx/native_expected_alternative.hpp').resolve(strict=True)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-fno-exceptions','-nostdinc','-nostdinc++','-O0','-I',frame]
    if not installed:
        base+=['-I',source]
    actions=[]

    def actual(label,argv,expected,target=False):
        prefix=out/f'{label}.trace'
        calls='execve,execveat,connect,open,openat,read,write,close,mmap,munmap,mremap,brk,clone,clone3,futex,exit,exit_group'
        command=['strace','--kill-on-exit','-ff','-ttt','-s','8192','-e','trace='+calls,'-o',str(prefix),*map(str,argv)]
        before=time.monotonic_ns()
        try:
            q=subprocess.run(command,cwd=out,env=env,capture_output=True,timeout=30 if target else 120)
        except subprocess.TimeoutExpired as failure:
            (out/f'{label}.stdout').write_bytes(failure.stdout or b'')
            (out/f'{label}.stderr').write_bytes(failure.stderr or b'')
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','label':label,'elapsedNs':time.monotonic_ns()-before}))
            raise
        elapsed=time.monotonic_ns()-before
        (out/f'{label}.stdout').write_bytes(q.stdout)
        (out/f'{label}.stderr').write_bytes(q.stderr)
        fs=list(out.glob(prefix.name+'.*'));raw='\n'.join(f.read_text(errors='replace') for f in fs)
        execs=re.findall(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw)
        row={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,'rc':q.returncode,
             'elapsedNs':elapsed,'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve()
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected,(label,q.stderr)
        return q,raw

    def strict_negatives():
        negative={}
        for label in ('runtime-object','address-use'):
            reject=out/f'{label}.obj';safety=out/f'{label}.safety.jsonl'
            diag=out/f'{label}.diagnostics.json'
            actual(label,[*base,'--strict',f'--safety-report={safety}',f'--diagnostic-facts={diag}',
                          '-c',fixture/f'{label}.cpp','-o',reject],1)
            report=rows(safety);facts=load(diag)
            assert not reject.exists() and not report[-1]['accepted'] and facts['complete'] and not facts['accepted']
            # Actual unsupported demand must be tied to the original
            # fixture source or to the exact checked class's demand refusal.
            findings=[x for x in report if x.get('code')=='CXN0001' and x.get('unsupported')]
            assert findings,report
            assert any(Path(x.get('file','')).name==label+'.cpp' or
                       (label=='address-use' and Path(x.get('file','')).name=='native_expected_alternative.hpp' and
                        x.get('message')=='expected alternative type-only constraint retains actual static storage demand')
                       for x in findings),report
            negative[label]={'safety':report,'diagnostics':facts}
        return negative

    if a.strict_negatives_only is not None:
        prior=a.strict_negatives_only.resolve(strict=True)
        observation=load(prior/'observation.json')
        assert observation['status']=='actual-native-expected-strict-constraint-only-pass'
        retained=observation['actions']
        assert [x['label'] for x in retained]==['positive','link','target'] and [x['rc'] for x in retained]==[0,0,42]
        assert all(Path(x['argv'][0]).resolve()==cxc for x in retained[:2])
        assert Path(retained[0]['argv'][-3]).resolve()==fixture/'main.cpp'
        assert Path(retained[2]['argv'][0]).resolve()==prior/'positive.app'
        old_obj=prior/'positive.obj';old_dep=prior/'positive.dependencies.json'
        old_safety=prior/'positive.safety.jsonl';old_app=prior/'positive.app'
        summary=observation['actualSummary'];assert summary==rows(old_safety)[-1]
        assert summary['accepted'] and all(summary[k] for k in ('validatedLowIR','validatedABI','validatedMachine','validatedObject'))
        assert summary['objectBytes']==old_obj.stat().st_size and old_obj.read_bytes()[:6]==b'\x7fELF\x02\x01'
        assert observation['dependencies']==load(old_dep) and observation['dependencies']['objectBytes']==old_obj.stat().st_size
        assert production_alt in {Path(i['path']).resolve() for i in observation['dependencies']['inputs']}
        assert observation['linkProof']['accepted'] and observation['linkProof']['executableBytes']==old_app.stat().st_size
        assert observation['physicalSymbols']['defined.txt'].strip().endswith(' T main') and not observation['physicalSymbols']['undefined.txt']
        prior_bytes={str(f):f.read_bytes() for f in (old_obj,old_dep,old_safety,old_app)}
        negative=strict_negatives()
        assert all(Path(f).read_bytes()==b for f,b in prior_bytes.items())
        receipt={'status':'actual-native-expected-strict-missing-negatives-pass',
                 'retainedPositiveReceipt':str(prior),'retainedActualActions':retained,
                 'retainedPositiveRecompiled':False,'retainedPositiveRetargeted':False,
                 'actions':actions,'negative':negative,'retainedInputsUnchanged':True,
                 'runtimeExpectedOwnershipProved':False,'returnedAggregateAbiProved':False,
                 'fullNativeStrictSelfBootstrapAccepted':False}
        (out/'observation.json').write_text(json.dumps(receipt,indent=2))
        print('S40_NATIVE_EXPECTED_ALTERNATIVE_STRICT_MISSING_NEGATIVES_ACTUAL_PASS',flush=True)
        return

    obj=out/'positive.obj';dep=out/'positive.dependencies.json'
    safety=out/'positive.safety.jsonl';diag=out/'positive.diagnostics.json'
    typed=out/'positive.typed.json'
    flags=[*base,f'--dependency-facts={dep}',f'--diagnostic-facts={diag}',f'--typed-facts={typed}']
    if not ordinary:
        flags+=['--strict',f'--safety-report={safety}']
    actual('positive',[*flags,'-c',fixture/'main.cpp','-o',obj],0)
    assert obj.read_bytes()[:6]==b'\x7fELF\x02\x01' and typed.stat().st_size>0
    d=load(dep);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
    inputs={Path(i['path']).resolve() for i in d['inputs']}
    assert {production_alt,frame/'dispatch_error.hpp'}<=inputs
    assert all(x.is_relative_to(sdk/"sysroot") or x.is_relative_to(frame)
               or x.is_relative_to(fixture) or (not installed and x.is_relative_to(source)) for x in inputs),inputs
    assert not any(x.name in ('expected','native_expected.hpp','utility_core.hpp') for x in inputs)
    assert any(x.name=='type_traits_core.hpp' for x in inputs) and any(x.name=='declval_core.hpp' for x in inputs)
    summary=None
    if not ordinary:
        summary=rows(safety)[-1]
        assert summary['accepted'] and all(summary[k] for k in ('validatedLowIR','validatedABI','validatedMachine','validatedObject'))
        assert summary['objectBytes']==obj.stat().st_size and summary['arrayPhysicalRegions']==4
        expected={'expectedAlternativePatternChecks':1,'expectedAlternativeConcreteChecks':2,
                  'expectedAlternativeAssertChecks':10,'expectedAlternativeValueChecks':2,
                  'expectedAlternativeAssertDemands':0,'expectedAlternativeValueDemands':0,
                  'expectedAlternativeAssertConsumed':4,'expectedAlternativeValueConsumed':2}
        assert all(summary[k]==v for k,v in expected.items()),summary
    physical_symbols={}
    for suffix,cmd in (('elf.txt',['/usr/bin/readelf','-Wah',str(obj)]),
                       ('defined.txt',['/usr/bin/nm','-C','--defined-only',str(obj)]),
                       ('undefined.txt',['/usr/bin/nm','-C','--undefined-only',str(obj)])):
        r=subprocess.run(cmd,capture_output=True,text=True,check=True).stdout
        (out/f'positive.{suffix}').write_text(r)
        if suffix in ('defined.txt','undefined.txt'):
            physical_symbols[suffix]=r
        if not ordinary:
            if suffix=='defined.txt':
                assert len(r.splitlines())==1 and r.strip().endswith(' T main'),r
            elif suffix=='undefined.txt':
                assert not r.strip(),r
    print('actual_physical_symbols='+json.dumps(physical_symbols),flush=True)
    if a.ordinary_installed_positive:
        # Exact demand correction: the pure-value fixture must not retain
        # those four actually observed weak members. Ordinary local array
        # images are independent and are recorded, not forbidden.
        for member in ('integral_constant<bool, false>::value','integral_constant<bool, true>::value',
                       'alternative<cxrt::DispatchError>::valid','alternative<unsigned long>::valid'):
            assert member not in physical_symbols['defined.txt'] and member not in physical_symbols['undefined.txt'],physical_symbols
        assert not physical_symbols['undefined.txt'].strip(),physical_symbols
    app=out/'positive.app';facts=out/'positive.link.json'
    actual('link',[*base,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
    assert proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    target_calls=[m[1] for m in re.finditer(r'(?m)^\d+\.\d+\s+(\w+)\(',raw)]
    assert all(n in ('execve','exit','exit_group') for n in target_calls),target_calls

    negative={}
    if a.ordinary_source:
        for label in ('const-alternative','reference-alternative','oversized-alternative','nontrivial-alternative'):
            reject=out/f'{label}.obj';facts=out/f'{label}.diagnostics.json'
            q,_=actual(label,[*base,f'--diagnostic-facts={facts}','-c',fixture/f'{label}.cpp','-o',reject],1)
            assert not reject.exists()
            report=load(facts);assert report['complete'] and not report['accepted']
            # Real instantiated assertion refusal, never merely an observer
            # or unrelated parser failure. Exact text may vary by producer.
            assert any('static assertion failed' in x['message'] and
                       x['location']['file'].endswith('native_expected_alternative.hpp')
                       for x in report['diagnostics']),report
            negative[label]=report
    elif not installed:
        negative.update(strict_negatives())


    receipt={'status':'actual-native-expected-ordinary-type-constraint-pass' if ordinary else 'actual-native-expected-strict-constraint-only-pass','actions':actions,
             'actualSummary':summary,'negative':negative,'targetSyscalls':target_calls,'linkProof':proof,
             'physicalSymbols':physical_symbols,'dependencies':d,
             'runtimeExpectedOwnershipProved':False,'returnedAggregateAbiProved':False,
             'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(receipt,indent=2))
    print('S40_NATIVE_EXPECTED_ALTERNATIVE_ORDINARY_ACTUAL_PASS' if ordinary else 'S40_NATIVE_EXPECTED_ALTERNATIVE_STRICT_ACTUAL_PASS',flush=True)


if __name__=='__main__':
    main()
