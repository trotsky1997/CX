#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual cx formal source tasks on matching installed Native CXC; never execute fixture objects."""
import argparse
import json
import os
import re
import struct
import sys
from pathlib import Path


OBLIGATIONS=(
    'source-normal-handoff-effects','preopt-caller-abi','selected-caller-abi',
    'physical-caller-footprint','normal-scalar-control','same-program-provider-machine',
    'same-program-layout-elf','exceptional-control-lifetime','general-abi','final-strict-admission')
EXEC=re.compile(r'^\s*(?P<pid>\d+)\s+(?P<time>\d+\.\d+)\s+execve\("(?P<path>[^"]+)",\s*(?P<args>\[.*?\]),\s*(?P<env>\[.*?\])\s*(?P<end>\)\s+=\s+0|(?:\)\s+)?<unfinished \.\.\.>)\s*$')
PINNED=re.compile(r'^\s*(?P<pid>\d+)\s+(?P<time>\d+\.\d+)\s+execveat\((?P<fd>\d+)<(?P<path>[^>]+)>,\s*"",\s*(?P<args>\[.*?\]),\s*(?P<env>\[.*?\]),\s*AT_EMPTY_PATH\s*(?P<end>\)\s+=\s+0|(?:\)\s+)?<unfinished \.\.\.>)\s*$')
RESUME=re.compile(r'^\s*(?P<pid>\d+)\s+\d+\.\d+\s+<\.\.\. (?P<syscall>execveat|execve) resumed>.*=\s+0\s*$')


def check(ok, message):
    if not ok:
        raise AssertionError(message)


def read_json(p):
    return json.loads(Path(p).read_text())


def actual_execs(trace):
    """Actual execve rows, including traced interleaving; no hidden shell or network."""
    raw=trace.read_text(errors='strict')
    check(not re.search(r'\bconnect\(',raw),raw)
    pending={};rows=[]
    for line in raw.splitlines():
        m=EXEC.match(line);syscall='execve'
        if not m:
            m=PINNED.match(line);syscall='execveat'
        if m:
            row={'path':str(Path(m['path']).resolve(strict=True)),
                 'argv':json.loads(m['args']),'environment':json.loads(m['env']),
                 'syscall':syscall,'time':m['time']}
            if syscall=='execveat':row['fd']=int(m['fd'])
            if m['end'].endswith('<unfinished ...>'):
                check(m['pid'] not in pending,line)
                pending[m['pid']]=row
            else: rows.append(row)
            continue
        m=RESUME.match(line)
        if m:
            check(m['pid'] in pending and pending[m['pid']]['syscall']==m['syscall'],line)
            rows.append(pending.pop(m['pid']))
            continue
        # A failed or unrecognized exec is not a permitted hidden action.
        check('execve(' not in line and 'execveat(' not in line and 'execve resumed' not in line and 'execveat resumed' not in line,line)
    check(not pending,pending)
    return sorted(rows,key=lambda r:r['time'])


def elf_object(path):
    raw=path.read_bytes()
    check(len(raw)>=64 and raw[:6]==b'\x7fELF\x02\x01',path)
    typ,mach=struct.unpack_from('<HH',raw,16)
    check((typ,mach)==(1,62),(path,typ,mach)) # ELF64 ET_REL x86-64, never runnable
    return len(raw)


def compiler_path_argument(argv,name,path):
    expected=str(path)
    check(argv.count(name+'='+expected)==1 or
          any(argv[i]==name and argv[i+1]==expected for i in range(len(argv)-1)),(name,argv))


def compile_contract(argv, cxc, sdk, out, operation, sources, includes):
    check(Path(argv[0]).resolve(strict=True)==cxc,argv)
    for flag in ('--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
                 '--sdk-component=freestanding-runtime','-ffreestanding','-nostdinc','-nostdinc++','-O0','-c'):
        check(argv.count(flag)==1,(flag,argv))
    compiler_path_argument(argv,'--sysroot',sdk/'sysroot')
    for include in includes:
        check(any(x=='-I'+str(include) for x in argv) or
              any(argv[i]=='-I' and argv[i+1]==str(include) for i in range(len(argv)-1)),argv)
    actual_sources=[Path(x).resolve(strict=True) for x in argv[1:] if x.endswith('.cpp')]
    check(actual_sources==sources,argv)
    obj=out/('program.o' if operation=='observe' else 'source.obj')
    compiler_path_argument(argv,'-o',obj)
    check(not any(x.startswith('--linker') or x=='--link-facts' for x in argv),argv)
    if operation=='observe':
        check('--strict' not in argv and '-flto=full' in argv and '-fno-exceptions' in argv,argv)
        compiler_path_argument(argv,'--emit-program-facts',out/'program.json')
        check(not any(x.startswith('--safety-report') or x.startswith('-fcx-safety-report') for x in argv),argv)
    else:
        check('--strict' in argv and '-flto=full' not in argv,argv)
        for flag,filename in (('-fcx-safety-report','safety.jsonl'),('--typed-facts','typed.json'),
                              ('--dependency-facts','dependencies.json'),('--diagnostic-facts','diagnostics.json')):
            compiler_path_argument(argv,flag,out/filename)
    return obj


def observe_program(out, sources, positive):
    report=read_json(out/'program.json')
    check(report['schema']=='cxc.lowir-program-facts.v1' and report['ok'] and not report['complete'],report)
    proof=report['formalProof']
    check(report['sources']==list(map(str,sources)),report['sources'])
    check(proof['schema']=='cxc.native-formal-observation.v1' and proof['scope']=='native.expected.normal-caller.v1' and proof['finalAdmission'] is False,proof)
    check(proof['status']==('observed' if positive else 'not-applicable'),proof)
    # The compiler's actual additive typed observation is not inferred from
    # names: verify exact report rows and independent existing observations.
    rows=proof['obligations']
    check(tuple(row['id'] for row in rows)==OBLIGATIONS,rows)
    states=tuple(row['state'] for row in rows)
    check(states==(('observed',)*5 if positive else ('not-run',)*5)+('pending',)*5,rows)
    reasons=tuple(row['reason'] for row in rows)
    check(reasons==((None,)*5 if positive else ('scope-not-selected',)+('prior-obligation',)*4)+
          ('outside-bounded-observation',)*4+('ordinary-observation-only',),rows)
    providers,caller=report['siteObservations']
    caller_checks=(caller['normalHandoff'],caller['normalCallEffectReconciliation'],
                   report['selectedCallerAbi'],report['physicalCallerAbi'],report['normalCallerScalarControl'])
    check(all(r['observed']==positive for r in caller_checks),caller_checks)
    check(not providers['normalHandoff']['observed'],providers)
    if positive:
        handoff,effects,abi,physical,control=caller_checks
        check(tuple(handoff[k] for k in ('providerClosures','ownerCount','regionCount','readCount'))==(3,4,10,6),handoff)
        check(effects['calls']==8 and abi['sealed'] and abi['calls']==8 and physical['calls']==8,caller_checks)
        check(control['sealed'] and control['hypotheses']==1024 and control['returns']==5,control)
    else:
        check(not caller['lexicalLocals'] and not caller['reads'] and not caller_checks[-1]['sealed'],caller)
        check(all(r.get('calls',0)==0 for r in caller_checks),caller_checks)
    return {'scope':proof['scope'],'proofStatus':proof['status'],'obligations':rows,
            'objectBytes':elf_object(out/'program.o'),'sources':list(map(str,sources))}


def read_safety(out):
    path=out/'safety.jsonl'
    if not path.exists():
        return [],None,None
    events=[json.loads(line) for line in path.read_text().splitlines() if line]
    policies=[x for x in events if x.get('kind')=='policy']
    summaries=[x for x in events if x.get('kind')=='summary']
    check(len(policies)<=1 and len(summaries)<=1,events)
    return events,policies[0] if policies else None,summaries[0] if summaries else None


def strict_result(label,out,source):
    events,policy,summary=read_safety(out)
    if label=='strict-semantic-refused':
        # Real prior template deduction fails in the frontend. There must
        # be no accepted Strict summary, object, or fabricated admission.
        check(not any(x.get('accepted') is True for x in events),events)
        diag=read_json(out/'diagnostics.json')
        check(diag['schema']=='cxc.native-diagnostic-facts.v1' and diag['complete'] and not diag['accepted'],diag)
        check(any(x['severity']=='error' and Path(x['location']['file']).resolve()==source and
                  x['location']['line']==3 for x in diag['diagnostics']),diag)
        return {'semanticRefusal':diag['diagnostics'],'safetySummary':summary}
    check(policy is not None and summary is not None,events)
    check(policy['schema']=='cxc.native.safety.v1' and policy['frontend']=='CXCfronted' and
          policy['backend']=='native' and policy['scope']=='native-runtime-scope-v1' and
          policy['mode']==1 and policy['cxxEdition']==23 and policy['fullStrict'] is False,policy)
    if label=='strict-safe':
        extent=elf_object(out/'source.obj')
        check(summary['accepted'] and summary['errors']==0 and summary['unsafe']==0 and
              summary['functions']>0 and summary['initializedFunctions']>0,summary)
        check(all(summary[k] for k in ('validatedLowIR','validatedMachine','validatedObject','validatedABI')) and
              summary['objectBytes']==extent and summary['machineInstructions']>0,summary)
        for name in ('typed.json','dependencies.json','diagnostics.json'):
            raw=read_json(out/name)
            check(raw['accepted'],(name,raw))
        deps=read_json(out/'dependencies.json')
        check(deps['complete'] and deps['objectBytes']==extent,summary)
        check(source in {Path(item['path']).resolve(strict=True) for item in deps['inputs']},deps)
        return {'safetyPolicy':policy,'safetySummary':summary,'objectBytes':extent}
    expected=('CXN1003',False,4,12) if label=='strict-refused' else ('CXN0001',True,2,19)
    check(not summary['accepted'] and not any(summary[k] for k in ('validatedMachine','validatedObject','validatedABI')),summary)
    diagnostics=[x for x in events if x.get('kind')=='diagnostic']
    check(any((x.get('code'),x.get('unsupported'),x.get('line'),x.get('column'))==expected and
              Path(x['file']).resolve()==source for x in diagnostics),diagnostics)
    return {'safetyPolicy':policy,'safetySummary':summary,'diagnostics':diagnostics}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx',type=Path,required=True)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-source',type=Path,required=True)
    p.add_argument('--cx-source',type=Path,required=True)
    p.add_argument('--receipts',type=Path,required=True)
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True)
    sdk=cxc.parent.parent;sysroot=(sdk/'sysroot').resolve(strict=True)
    cxc_source=a.cxc_source.resolve(strict=True);cx_source=a.cx_source.resolve(strict=True)
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.dont_write_bytecode=True
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger, identity
    ledger=ActionLedger(a.receipts)
    d=ledger.directory
    trace_tool=Path('/usr/bin/strace').resolve(strict=True)
    samples=cxc_source/'dev/tests/fixtures'
    observe=samples/'native_expected_return';strict=samples/'native_strict_scope'
    provider=(observe/'provider.cpp').resolve(strict=True)
    provider_header=(observe/'provider.hpp').resolve(strict=True)
    includes=[(cx_source/'src/runtime').resolve(strict=True)]
    missing=d/'intentionally-nonexistent.cpp'
    check(not missing.exists(),missing)
    cases=[
        ('observe-positive','observe',[provider,observe/'consumer.cpp'],3,'pending',False),
        ('observe-unguarded','observe',[provider,observe/'unguarded-caller.cpp'],3,'pending',True),
        ('observe-wrong','observe',[provider,observe/'wrong-guard-caller.cpp'],3,'pending',True),
        ('strict-safe','strict',[strict/'safe-addition.cpp'],0,'verified-scoped',False),
        ('strict-refused','strict',[strict/'cfg-zero-uninit.cpp'],1,'refused',False),
        ('strict-pending','strict',[strict/'abi-unknown-extern.cpp'],3,'pending',False),
        ('strict-semantic-refused','strict',[strict/'template-deduced-mismatch.cpp'],1,'refused',True),
        ('missing-source','strict',[missing],2,'invalid',True),
    ]
    # Use a bounded non-secret environment for the CLI. The actual
    # selected process transport itself supplies only LC_ALL and NO_COLOR
    # to the pinned child; trace verifies this of each compiler/probe.
    os.environ.clear()
    os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    for label,operation,raw_sources,rc,status,json_mode in cases:
        valid=label!='missing-source'
        sources=[x.resolve(strict=valid) for x in raw_sources]
        out=d/(label+'-task');trace=d/(label+'.trace')
        argv=[cx,'formal',operation,*sources,'--cxc',cxc,'--out',out]
        inc=includes if operation=='observe' else []
        for include in inc:argv.extend(['--include',include])
        if json_mode:argv.append('--json')
        wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192','-e','trace=execve,execveat,connect','-o',trace,*argv]
        outputs=[trace];absent=[]
        if valid:
            outputs += [out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr','compiler.stdout','compiler.stderr')]
            if operation=='observe':
                outputs += [out/'program.json',out/'program.o']
            elif label=='strict-safe':
                outputs += [out/x for x in ('source.obj','safety.jsonl','typed.json','dependencies.json','diagnostics.json')]
            elif label=='strict-semantic-refused':
                outputs += [out/'diagnostics.json'];absent += [out/'source.obj']
            else:
                outputs += [out/'safety.jsonl'];absent += [out/'source.obj']
        else:
            absent += [out]
        inputs=[cx,cxc,sysroot,harness]
        if valid:inputs+=sources
        if operation=='observe':inputs += [provider_header,*includes]
        outer=ledger.run(label,wrapped,inputs=inputs,outputs=outputs,absent=absent,expected_rc=rc,timeout=180)
        try:
            seen=actual_execs(trace)
            check(seen and seen[0]['syscall']=='execve' and seen[0]['path']==str(cx) and
                  seen[0]['argv']==list(map(str,argv)),seen)
            check(all(x['path']==str(cxc) and x['syscall']=='execveat' and x['fd']>=3 and
                      x['environment']==['LC_ALL=C','NO_COLOR=1'] for x in seen[1:]),seen)
            if not valid:
                check(len(seen)==1 and not out.exists() and not missing.exists(),seen)
                invalid=read_json(d/(label+'.stdout'))
                check(invalid['schema']=='cx.formal.task.v1' and invalid['status']=='invalid' and
                      invalid['exitCode']==2 and invalid['compilerActions']==invalid['discoveryActions']==0 and
                      invalid['compilerExit'] is None and invalid['argv']==[] and invalid['discovery']==[] and
                      invalid['fullStrict'] is False and invalid['scopedStrictAccepted'] is False and
                      invalid['finalAdmission'] is False,invalid)
                results[label]={'actualExecs':seen,'status':status,'compileActions':0,'discoveryActions':0}
            else:
                receipt=read_json(out/'receipt.json')
                check(receipt['schema']=='cx.formal.task.v1' and receipt['operation']==operation and
                      receipt['status']==status and receipt['exitCode']==rc and receipt['compilerActions']==1 and
                      receipt['sources']==list(map(str,sources)) and Path(receipt['directory'])==out and
                      receipt['fullStrict'] is False and receipt['finalAdmission'] is False and
                      receipt['scopedStrictAccepted']==(label=='strict-safe'),receipt)
                if json_mode:check(read_json(d/(label+'.stdout'))==receipt,receipt)
                compiler_argv=receipt['argv']
                actual_compilers=[row['argv'] for row in seen[1:]]
                check(actual_compilers.count(compiler_argv)==1,seen)
                obj=compile_contract(compiler_argv,cxc,sdk,out,operation,sources,inc)
                probes=receipt['discovery']
                check([x['role'] for x in probes]==['version','sdk'],probes)
                check(all(x['exitCode']==0 and (x['elapsedNs'] is None or
                          (type(x['elapsedNs']) is int and x['elapsedNs']>=0)) for x in probes),probes)
                discovery=[x['argv'] for x in probes]
                check(receipt['discoveryActions']==len(probes)==2 and
                      actual_compilers==discovery+[compiler_argv],(seen,receipt))
                expected_discovery=[[str(cxc),'--backend=native','--version','--json'],
                    [str(cxc),'sdk','inspect','--root',str(sdk),'--target','linux-x64','--json','--component','freestanding-runtime']]
                check(discovery==expected_discovery,discovery)
                check(all(x['launchResult']==0 for x in probes),probes)
                compile_action=receipt['compilerAction']
                check(compile_action['role']=='compiler' and compile_action['argv']==compiler_argv and
                      compile_action['exitCode']==receipt['compilerExit'] and compile_action['launchResult']==0,compile_action)
                check(receipt['sdkRoot']==str(sdk) and receipt['selectedSdk']==str(sdk) and
                      receipt['sysroot']==str(sysroot),receipt)
                check(all('-c' not in v and '--strict' not in v and not any(x.startswith('--emit-program-facts') for x in v)
                          for v in discovery),discovery)
                raw=receipt['raw']
                common={'versionStdout','versionStderr','sdkStdout','sdkStderr','compilerStdout','compilerStderr','object'}
                expected_keys=common|({'program'} if operation=='observe' else {'safety','typed','dependencies','diagnostics'})
                check(set(raw)==expected_keys,raw)
                actual_names={'versionStdout':'version.stdout','versionStderr':'version.stderr',
                    'sdkStdout':'sdk.stdout','sdkStderr':'sdk.stderr','compilerStdout':'compiler.stdout','compilerStderr':'compiler.stderr'}
                for key,name in actual_names.items():
                    path=Path(raw[key])
                    check(path==out/name and path.resolve().is_relative_to(out) and path.is_file(),(key,path))
                version=read_json(out/'version.stdout');sdk_report=read_json(out/'sdk.stdout')
                check(version['schema']=='cxc.driver.v1' and version['backend']=='native' and
                      version['frontend']=='CXCfronted' and version['gnuDriver'] is None and
                      version['available'] is True and version['inProcess'] is True and
                      version['fullStrict'] is False,version)
                check(sdk_report['schema']=='cxc.native-sdk-discovery.v1' and sdk_report['accepted'] and
                      sdk_report['backend']=='native' and sdk_report['frontend']=='CXCfronted' and
                      sdk_report['version']==version['version'] and sdk_report['profile']=='native-freestanding-runtime' and
                      sdk_report['target']=='linux-x64' and sdk_report['root']==str(sdk) and
                      sdk_report['sysroot']==str(sysroot) and sdk_report['driver']==str(cxc) and
                      sdk_report['driverIdentity']=='same-file',sdk_report)
                check(Path(raw['object'])==obj,raw)
                filenames={'program':'program.json'} if operation=='observe' else {
                    'safety':'safety.jsonl','typed':'typed.json','dependencies':'dependencies.json','diagnostics':'diagnostics.json'}
                for k,v in filenames.items():check(Path(raw[k])==out/v,raw)
                if operation=='observe':
                    check(receipt['compilerExit']==0 and receipt['finalAdmission'] is False,receipt)
                    detail=observe_program(out,sources,label=='observe-positive')
                    check(receipt['formalProof']==read_json(out/'program.json')['formalProof'] and
                          receipt['programComplete'] is False,receipt)
                else:
                    check((receipt['compilerExit']==0)==(label=='strict-safe'),receipt)
                    if label!='strict-safe':check(not obj.exists(),obj)
                    detail=strict_result(label,out,sources[0])
                    if label!='strict-semantic-refused':
                        events,policy,summary=read_safety(out)
                        check(receipt['safety']=={'policy':policy,'summary':summary,
                              'diagnostics':[x for x in events if x.get('kind')=='diagnostic']},receipt)
                results[label]={'actualExecs':seen,'status':status,'compileActions':1,
                    'discoveryActions':len(discovery),'actualCompilerArgv':compiler_argv,'rawObservation':detail,
                    'actualTaskFiles':[identity(p) for p in sorted(out.iterdir()) if p.is_file()]}
            disposition='observed' if rc==0 else 'pending' if rc==3 else 'expected-refusal'
            ledger.observe(label,disposition,f'actual CLI status {status}, raw proof/object and process provenance checked')
        except Exception as ex:
            ledger.observe(label,'observer-failed',str(ex))
            raise
        (d/'formal-integration-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
        print(label,status,rc,outer['elapsedNs'],flush=True)
    check(sum(x['compileActions'] for x in results.values())==7 and len(results)==8,results)
    total={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
           'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
           'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values())}
    check(total=={'actualCliActions':8,'actualCompilerActions':7,'actualMetadataActions':14,'actualExternalInvocations':29},total)
    (d/'formal-integration-observations.json').write_text(json.dumps({'actions':results,'totals':total},indent=2)+'\n')
    print('ACTUAL_CX_FORMAL_SOURCE_TASK_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
