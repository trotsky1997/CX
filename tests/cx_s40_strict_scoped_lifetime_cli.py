#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual bounded same-program closed lifetime through matching cx strict."""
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
from cx_s40_strict_provider_layout_elf_cli import no_unwind
from cx_s40_strict_entry_abi_active_init_cli import active_init

LIFETIME_KEYS={'observed','failure','caller','generalReachableExceptionPending','finalAdmission'}


def graph_contract(graph):
    check(graph['schema']=='cxc.native-formal-rule-graph.v2' and graph['scope']=='native.expected.normal-caller.v1'
          and graph['registryRevision']==4,graph)
    rules=graph['rules']
    check(tuple(x['id'] for x in rules)==OBLIGATIONS,rules)
    for i,row in enumerate(rules):
        check(set(row)=={'id','implementation','prerequisites','requirements','invalidatedBy','diagnostics'} and
              row['implementation']==('active' if i<8 else 'pending') and
              row['prerequisites']==[OBLIGATIONS[x] for x in EDGES[i]] and
              row['requirements']==list(REQUIREMENTS[i]) and row['invalidatedBy']==list(REVISIONS[i]) and
              row['diagnostics']==(['CXN0001','CXN1003'] if i in (7,9) else ['CXN0001']),row)
    check(graph['diagnosticCategories']==[
        {'code':'CXN0001','category':'unsupported','meaning':'required proof unavailable or outside checked scope'},
        {'code':'CXN1003','category':'possibly-uninitialized-read','meaning':'possibly uninitialized scalar read'},
    ],graph)


def lifetime(row,positive,caller=None):
    check(set(row)==LIFETIME_KEYS and row['observed'] is positive and
          row['generalReachableExceptionPending'] is True and row['finalAdmission'] is False,row)
    if positive:
        check(row['failure'] is None and type(row['caller']) is int and row['caller']==caller,row)
    else:
        check(row['failure']=='no-scoped-lifetime' and row['caller'] is None,row)


def proof_contract(out,sources,case):
    positive=case is None
    report=read_json(out/'program.json')
    check(report['schema']=='cxc.lowir-program-facts.v1' and report['stage']=='preopt-program-facts' and
          report['factsSchema']=='cxc.lowir-facts.v1' and report['ok'] is True and report['complete'] is False and
          report['sources']==list(map(str,sources)) and report['optimizationChanged'] is False and
          report['requested']==report['loweringDevice']=='cpu' and report['target']=='linux',report)
    proof=report['formalProof'];rows=proof['obligations']
    check(proof['schema']=='cxc.native-formal-observation.v1' and proof['scope']=='native.expected.normal-caller.v1' and
          proof['finalAdmission'] is False and proof['status']==('observed' if positive else 'not-applicable') and
          tuple(x['id'] for x in rows)==OBLIGATIONS,proof)
    check(tuple(x['state'] for x in rows)==(('observed',)*8 if positive else ('not-run',)*8)+('pending',)*2 and
          tuple(x['reason'] for x in rows)==((None,)*8 if positive else ('scope-not-selected',)+('prior-obligation',)*7)+
          ('outside-bounded-observation','ordinary-observation-only'),rows)
    graph=proof['ruleGraph'];graph_contract(graph)
    provider,consumer=report['siteObservations']
    for unit,observed in ((provider,False),(consumer,positive)):
        no_unwind(unit['closedNoUnwind'],observed)
        active_init(unit['activeInitializationOwnership'],observed)
        if observed:check(unit['closedNoUnwind']['placedLowirInstructions']==106,unit['closedNoUnwind'])
    # The new joint rule must be a fact on the same actual source/Program
    # caller, not a conjunction formed by the CLI from historic booleans.
    selected=report['selectedCallerAbi'];entry=report['normalProgramEntryAbi']
    check(report['normalProviderMachine']['observed'] is positive and
          report['normalProviderLayoutElf']['observed'] is positive and
          entry['observed'] is positive and entry['generalAbiPending'] is True and entry['finalAdmission'] is False,report)
    caller=None
    if positive:
        caller=selected['caller']
        check(type(caller) is int and selected['observed'] is True and
              [r['symbol'] for r in entry['rows'] if r['role']=='caller']==[caller] and
              consumer['normalHandoff']['observed'] is True and consumer['normalCallEffectReconciliation']['observed'] is True,
              (selected,entry,consumer))
    lifetime(provider['scopedClosedLifetime'],False)
    lifetime(consumer['scopedClosedLifetime'],positive,caller)
    return {'objectBytes':elf_object(out/'program.o'),'formalProof':proof,
            'providerScopedClosedLifetime':provider['scopedClosedLifetime'],
            'callerScopedClosedLifetime':consumer['scopedClosedLifetime'],
            'providerNoUnwind':provider['closedNoUnwind'],'callerNoUnwind':consumer['closedNoUnwind'],
            'providerActiveInit':provider['activeInitializationOwnership'],'callerActiveInit':consumer['activeInitializationOwnership'],
            'normalProgramEntryAbi':entry}


def run_source(ledger, trace_tool, cx, cxc, sdk, sources, include, provider_header, provider, harness, label, reason):
    d=ledger.directory;out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict','observe',*sources,'--cxc',cxc,'--out',out,'--include',include]
    if reason is not None:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    expected=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr',
                                     'compiler.stdout','compiler.stderr','program.json','program.o')]
    expected_rc=3
    expected_status='pending'
    row=ledger.run(label,wrapped,inputs=[trace_tool,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,provider,include],
                   outputs=expected,expected_rc=expected_rc,timeout=180)
    try:
        seen=actual_execs(trace)
        check(len(seen)==4 and seen[0]['path']==str(cx) and seen[0]['argv']==list(map(str,argv)),seen)
        check(all(x['path']==str(cxc) and x['syscall']=='execveat' and x['fd']>=3 and
                  x['environment']==['LC_ALL=C','NO_COLOR=1'] for x in seen[1:]),seen)
        receipt=read_json(out/'receipt.json')
        check(receipt['schema']=='cx.strict.task.v2' and receipt['operation']=='observe' and receipt['status']==expected_status
              and receipt['exitCode']==expected_rc and receipt['compilerExit']==0 and receipt['compilerActions']==1
              and receipt['discoveryActions']==2 and receipt['sources']==list(map(str,sources)) and
              Path(receipt['directory'])==out and receipt['fullStrict'] is False and
              receipt['scopedStrictAccepted'] is False and receipt['finalAdmission'] is False and
              receipt['programComplete'] is False,receipt)
        if reason is not None:check(read_json(d/(label+'.stdout'))==receipt,receipt)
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
        detail=proof_contract(out,sources,reason)
        check(receipt['formalProof']==detail['formalProof'],receipt)
        ledger.observe(label,'expected-refusal' if expected_rc==1 else 'pending','actual same-Program scoped closed lifetime observation or genuine no-plan; no admission')
        print(label,expected_status,expected_rc,row['elapsedNs'],flush=True)
        return {'status':expected_status,'receipt':str(out/'receipt.json'),'actualExecs':seen,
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
    for label,name,case in [('observe-positive','consumer.cpp',None),('observe-unguarded','unguarded-caller.cpp','no-plan')]:
        results[label]=run_source(ledger,trace_tool,cx,cxc,sdk,[provider,(src/name).resolve(strict=True)],
                                  include,provider_header,provider,harness,label,case)
        (d/'scoped-lifetime-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    positive=results['observe-positive']['rawObservation']['formalProof'];graph=positive['ruleGraph']
    check(results['observe-unguarded']['rawObservation']['formalProof']['ruleGraph']==graph,'actual graph mismatch')
    states={x['id']:x['state'] for x in positive['obligations']}
    ready=[r['id'] for r in graph['rules'] if states[r['id']]=='pending' and all(states[p]=='observed' for p in r['prerequisites'])]
    receipt=d/'observe-positive-task/receipt.json'
    results['inspect-positive-next']=query(ledger,trace_tool,cx,'inspect-positive-next',
        ['strict','inspect',receipt,'--next'],3,[receipt],[receipt.parent,d/'observe-unguarded-task'],
        lambda p:inspect_next(p,receipt,'ready',ready))
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(totals=={'actualCliActions':3,'actualCompilerActions':2,'actualMetadataActions':4,
                   'actualExternalInvocations':9,'targetActions':0},totals)
    (d/'scoped-lifetime-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_SCOPED_LIFETIME_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
