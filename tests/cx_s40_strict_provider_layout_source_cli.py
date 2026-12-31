#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinal6 source/preopt layout observations through matching cx strict."""
import argparse
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import (
    OBLIGATIONS, actual_execs, check, compile_contract, elf_object, read_json,
)
from cx_s40_strict_provider_machine_cli import proof_contract as machine_contract

KEYS={'sourceObserved','sourceFailure','symbol','line','column','queries','values',
      'preoptObserved','preoptFailure','items','bytes','alignment','placedElfPending','finalAdmission'}


def refused_layout(row,reason):
    check(set(row)==KEYS and row['sourceObserved'] is False and row['preoptObserved'] is False
          and row['sourceFailure']==reason and row['preoptFailure']==reason and
          row['symbol'] is None and row['line']==row['column']==row['queries']==row['items']==row['bytes']==row['alignment']==0
          and row['values']==[] and row['placedElfPending'] is True and row['finalAdmission'] is False,row)


def layout_contract(out,sources,reason):
    report=read_json(out/'program.json')
    check(report['schema']=='cxc.lowir-program-facts.v1' and report['stage']=='preopt-program-facts' and
          report['factsSchema']=='cxc.lowir-facts.v1' and report['ok'] is True and report['complete'] is False and
          report['sources']==list(map(str,sources)) and report['optimizationChanged'] is False and
          report['requested']==report['loweringDevice']=='cpu' and report['target']=='linux',report)
    proof=report['formalProof'];machine=report['normalProviderMachine']
    check(proof['schema']=='cxc.native-formal-observation.v1' and
          proof['scope']=='native.expected.normal-caller.v1' and proof['finalAdmission'] is False and
          proof['ruleGraph']['registryRevision']==2,proof)
    rows=proof['obligations']
    check(tuple(r['id'] for r in rows)==OBLIGATIONS,rows)
    check(rows[6]['state']=='pending' and rows[6]['reason']=='outside-bounded-observation',rows)
    check(tuple(r['state'] for r in rows[6:])==('pending',)*4,rows)
    if reason is None:
        # Reuse the actual accepted prior bounded machine evidence only as
        # prerequisite, not as proof of placed layout or final admission.
        machine_contract(out,sources,True)
    else:
        # The control changes only a layout declaration, not the actual
        # provider or caller returns. Observe the real producer result;
        # never invent a machine seal if it is absent in that source group.
        if machine['observed']:
            check(machine['sealed'] is True and proof['status']=='observed' and
                  all(x['state']=='observed' and x['reason'] is None for x in rows[:6]),proof)
        else:
            check(rows[5]['state']!='observed' and proof['status']!='observed',proof)
    provider,consumer=report['siteObservations']
    a=provider['providerLayoutSource'];b=consumer['providerLayoutSource']
    if reason is None:
        check(set(a)==KEYS and a['sourceObserved'] is True and a['sourceFailure'] is None and
              type(a['symbol']) is int and a['symbol']>=0 and a['line']==4 and a['column']>0 and
              a['queries']==6 and a['values']==[24,8,16,8,16,8] and a['preoptObserved'] is True and
              a['preoptFailure'] is None and a['items']==6 and a['bytes']==48 and a['alignment']==16 and
              a['placedElfPending'] is True and a['finalAdmission'] is False,a)
    else:refused_layout(a,reason)
    refused_layout(b,'no-provider-layout-source')
    return {'objectBytes':elf_object(out/'program.o'),'formalProof':proof,'normalProviderMachine':machine,
            'providerLayoutSource':a,'consumerLayoutSource':b}


def run_source(ledger, trace_tool, cx, cxc, sdk, sources, include, provider_header, provider, harness, label, reason):
    d=ledger.directory;out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict','observe',*sources,'--cxc',cxc,'--out',out,'--include',include]
    if reason is not None:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    expected=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr',
                                     'compiler.stdout','compiler.stderr','program.json','program.o')]
    row=ledger.run(label,wrapped,inputs=[trace_tool,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,provider,include],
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
        detail=layout_contract(out,sources,reason)
        check(receipt['formalProof']==detail['formalProof'],receipt)
        ledger.observe(label,'pending','actual source-layout/preopt observation or scoped refusal and physical ordinary object; no admission')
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
    consumer=(src/'consumer.cpp').resolve(strict=True);wrong=(src/'wrong-layout-order.cpp').resolve(strict=True)
    duplicate=(src/'duplicate-layout-object.cpp').resolve(strict=True)
    # These are real retained source controls, not fabricated report records.
    raw=provider.read_bytes()
    before=b'sizeof(cxrt::DispatchResult),alignof(cxrt::DispatchResult)'
    after=b'alignof(cxrt::DispatchResult),sizeof(cxrt::DispatchResult)'
    check(raw.count(before)==1 and wrong.read_bytes()==raw.replace(before,after,1),wrong)
    start=raw.index(b'extern "C" const unsigned long s40_expected_return_layout[6]')
    end=raw.index(b'};\n',start)+3
    expected=b'// SPDX-License-Identifier: Apache-2.0\n#include "provider.cpp"\n'+raw[start:end].replace(
        b's40_expected_return_layout',b's40_duplicate_layout',1)
    check(duplicate.read_bytes()==expected,duplicate)
    include=(cx_source/'src/runtime').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    cases=[
        ('observe-positive',provider,None),
        ('observe-layout-wrong-order',wrong,'layout-query-order'),
        ('observe-layout-duplicate',duplicate,'duplicate-provider-layout-source'),
    ]
    for label,source,reason in cases:
        results[label]=run_source(ledger,trace_tool,cx,cxc,sdk,[source,consumer],include,
                                  provider_header,provider,harness,label,reason)
        (d/'provider-layout-source-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    graph=results['observe-positive']['rawObservation']['formalProof']['ruleGraph']
    check(all(x['rawObservation']['formalProof']['ruleGraph']==graph for x in results.values()),'actual registry changed by source layout control')
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(totals=={'actualCliActions':3,'actualCompilerActions':3,'actualMetadataActions':6,
                   'actualExternalInvocations':12,'targetActions':0},totals)
    (d/'provider-layout-source-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_PROVIDER_LAYOUT_SOURCE_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
