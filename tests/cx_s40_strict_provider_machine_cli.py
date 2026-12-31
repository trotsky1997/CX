#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual same-program provider-machine observation via matching cx strict."""
import argparse
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import (
    OBLIGATIONS, actual_execs, check, compile_contract, elf_object, read_json,
)
from cx_s40_strict_native_v2_integration_cli import (
    EDGES, REQUIREMENTS, REVISIONS, inspect_next, query,
)


def proof_contract(out, sources, positive):
    report=read_json(out/'program.json')
    check(report['schema']=='cxc.lowir-program-facts.v1' and report['stage']=='preopt-program-facts'
          and report['factsSchema']=='cxc.lowir-facts.v1' and report['ok'] is True and
          report['complete'] is False and report['optimizationChanged'] is False and
          report['requested']==report['loweringDevice']=='cpu' and report['target']=='linux'
          and report['sources']==list(map(str,sources)),report)
    proof=report['formalProof']
    check(proof['schema']=='cxc.native-formal-observation.v1' and
          proof['scope']=='native.expected.normal-caller.v1' and proof['finalAdmission'] is False and
          proof['status']==('observed' if positive else 'not-applicable'),proof)
    rows=proof['obligations']
    check(tuple(x['id'] for x in rows)==OBLIGATIONS,rows)
    check(tuple(x['state'] for x in rows)==(('observed',)*6 if positive else ('not-run',)*6)+('pending',)*4,rows)
    check(tuple(x['reason'] for x in rows)==((None,)*6 if positive else ('scope-not-selected',)+('prior-obligation',)*5)+
          ('outside-bounded-observation',)*3+('ordinary-observation-only',),rows)
    graph=proof['ruleGraph']
    check(graph['schema']=='cxc.native-formal-rule-graph.v2' and graph['scope']==proof['scope']
          and graph['registryRevision']==2,graph)
    rules=graph['rules']
    check(tuple(x['id'] for x in rules)==OBLIGATIONS,rules)
    for i,row in enumerate(rules):
        check(set(row)=={'id','implementation','prerequisites','requirements','invalidatedBy','diagnostics'} and
              row['implementation']==('active' if i<6 else 'pending') and
              row['prerequisites']==[OBLIGATIONS[x] for x in EDGES[i]] and
              row['requirements']==list(REQUIREMENTS[i]) and row['invalidatedBy']==list(REVISIONS[i]) and
              row['diagnostics']==(['CXN0001','CXN1003'] if i in (7,9) else ['CXN0001']),row)
    check(graph['diagnosticCategories']==[
        {'code':'CXN0001','category':'unsupported','meaning':'required proof unavailable or outside checked scope'},
        {'code':'CXN1003','category':'possibly-uninitialized-read','meaning':'possibly uninitialized scalar read'},
    ],graph)
    providers,caller=report['siteObservations']
    upstream=(caller['normalHandoff'],caller['normalCallEffectReconciliation'],report['selectedCallerAbi'],
              report['physicalCallerAbi'],report['normalCallerScalarControl'])
    check(all(x['observed'] is positive for x in upstream) and not providers['normalHandoff']['observed'],upstream)
    machine=report['normalProviderMachine']
    check(set(machine)=={'sealed','sealFailure','observed','failure','functions','instructions','bytes','stores',
                        'returns','destructorChecks','callerRelocations','definitions','layoutElfPending',
                        'finalAdmission','providers'} and machine['sealed'] is positive and
          machine['observed'] is positive and machine['layoutElfPending'] is True and machine['finalAdmission'] is False,machine)
    counts=tuple(machine[x] for x in ('functions','instructions','bytes','stores','returns','destructorChecks',
                                      'callerRelocations','definitions'))
    if positive:
        check(counts==(3,20,47,8,3,11,8,5),machine)
        check(machine['sealFailure'] is None and machine['failure'] is None,machine)
        handoff,effects,abi,physical,control=upstream
        check(tuple(handoff[x] for x in ('providerClosures','ownerCount','regionCount','readCount'))==(3,4,10,6)
              and effects['calls']==abi['calls']==physical['calls']==8 and abi['sealed']
              and control['sealed'] and control['hypotheses']==1024 and control['returns']==5,upstream)
        actual=machine['providers']
        check(len(actual)==3 and all(set(x)=={'symbol','return','lastStore','errorAlternative','enumBits','stores','destructorChecks'} for x in actual),actual)
        check(tuple(x['symbol'] for x in actual)==(1,2,3),actual)
        check(tuple(tuple(x[k] for k in ('return','lastStore','errorAlternative','enumBits','stores','destructorChecks')) for x in actual)==
              ((10,9,True,0,3,4),(10,9,True,1,3,4),(7,6,False,0,2,3)),actual)
    else:
        check(counts==(0,)*8 and machine['providers']==[] and not caller['lexicalLocals'] and not caller['reads']
              and not upstream[-1]['sealed'],machine)
    return {'objectBytes':elf_object(out/'program.o'),'formalProof':proof,'normalProviderMachine':machine}


def run_source(ledger, trace_tool, cx, cxc, sdk, sources, include, provider_header, harness, label, positive):
    d=ledger.directory;out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict','observe',*sources,'--cxc',cxc,'--out',out,'--include',include]
    if not positive:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    expected=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr',
                                     'compiler.stdout','compiler.stderr','program.json','program.o')]
    row=ledger.run(label,wrapped,inputs=[trace_tool,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,include],
                   outputs=expected,expected_rc=3,timeout=180)
    try:
        seen=actual_execs(trace)
        check(len(seen)==4 and seen[0]['path']==str(cx) and seen[0]['argv']==list(map(str,argv)),seen)
        check(all(x['path']==str(cxc) and x['syscall']=='execveat' and x['fd']>=3 and
                  x['environment']==['LC_ALL=C','NO_COLOR=1'] for x in seen[1:]),seen)
        receipt=read_json(out/'receipt.json')
        check(receipt['schema']=='cx.strict.task.v2' and receipt['operation']=='observe' and receipt['status']=='pending'
              and receipt['exitCode']==3 and receipt['compilerExit']==0 and receipt['compilerActions']==1
              and receipt['discoveryActions']==2 and receipt['sources']==list(map(str,sources)) and
              Path(receipt['directory'])==out and receipt['fullStrict'] is False and
              receipt['scopedStrictAccepted'] is False and receipt['finalAdmission'] is False and
              receipt['programComplete'] is False,receipt)
        if not positive:check(read_json(d/(label+'.stdout'))==receipt,receipt)
        compiler_argv=receipt['argv']
        obj=compile_contract(compiler_argv,cxc,sdk,out,'observe',sources,[include])
        probes=receipt['discovery']
        discovery=[[str(cxc),'--backend=native','--version','--json'],
                   [str(cxc),'sdk','inspect','--root',str(sdk),'--target','linux-x64','--json','--component','freestanding-runtime']]
        check([x['role'] for x in probes]==['version','sdk'] and [x['argv'] for x in probes]==discovery and
              all(x['exitCode']==0 and x['launchResult']==0 for x in probes),probes)
        check([x['argv'] for x in seen[1:]]==discovery+[compiler_argv],seen)
        action=receipt['compilerAction']
        check(action['role']=='compiler' and action['argv']==compiler_argv and
              action['exitCode']==0 and action['launchResult']==0,action)
        check(receipt['sdkRoot']==str(sdk) and receipt['selectedSdk']==str(sdk) and receipt['sysroot']==str(sdk/'sysroot'),receipt)
        check(Path(receipt['raw']['object'])==obj and Path(receipt['raw']['program'])==out/'program.json',receipt)
        version=read_json(out/'version.stdout');sdk_report=read_json(out/'sdk.stdout')
        check(version['schema']=='cxc.driver.v1' and version['backend']=='native' and version['frontend']=='CXCfronted'
              and version['gnuDriver'] is None and version['available'] is True and sdk_report['accepted'] is True and
              sdk_report['driverIdentity']=='same-file' and sdk_report['driver']==str(cxc),sdk_report)
        detail=proof_contract(out,sources,positive)
        check(receipt['formalProof']==detail['formalProof'],receipt)
        ledger.observe(label,'pending','actual ordinary provider-machine producer report and physical object; no admission')
        print(label,'pending',3,row['elapsedNs'],flush=True)
        return {'status':'pending','receipt':str(out/'receipt.json'),'actualExecs':seen,
                'compileActions':1,'discoveryActions':2,'rawObservation':detail}
    except Exception as ex:
        ledger.observe(label,'observer-failed',str(ex));raise


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('cx','cxc','cxc-source','cx-source','receipts'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cxc_source=a.cxc_source.resolve(strict=True);cx_source=a.cx_source.resolve(strict=True)
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    ledger=ActionLedger(a.receipts);d=ledger.directory
    trace_tool=Path('/usr/bin/strace').resolve(strict=True);src=cxc_source/'dev/tests/fixtures/native_expected_return'
    provider=(src/'provider.cpp').resolve(strict=True);provider_header=(src/'provider.hpp').resolve(strict=True)
    include=(cx_source/'src/runtime').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    for label,name,positive in [('observe-positive','consumer.cpp',True),('observe-unguarded','unguarded-caller.cpp',False)]:
        results[label]=run_source(ledger,trace_tool,cx,cxc,sdk,[provider,(src/name).resolve(strict=True)],
                                  include,provider_header,harness,label,positive)
        (d/'provider-machine-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    check(results['observe-positive']['rawObservation']['formalProof']['ruleGraph']==
          results['observe-unguarded']['rawObservation']['formalProof']['ruleGraph'],'actual graph mismatch')
    receipt=d/'observe-positive-task/receipt.json'
    results['inspect-positive-next']=query(ledger,trace_tool,cx,'inspect-positive-next',
        ['strict','inspect',receipt,'--next'],3,[receipt],
        [receipt.parent,d/'observe-unguarded-task'],
        lambda p:inspect_next(p,receipt,'ready',[OBLIGATIONS[6],OBLIGATIONS[7]]))
    counts={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(counts=={'actualCliActions':3,'actualCompilerActions':2,'actualMetadataActions':4,'actualExternalInvocations':9,
                   'targetActions':0},counts)
    (d/'provider-machine-observations.json').write_text(json.dumps({'actions':results,'totals':counts},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_PROVIDER_MACHINE_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
