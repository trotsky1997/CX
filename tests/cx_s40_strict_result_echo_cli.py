#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual source-lowered indirect result pointer echo, not general ABI admission."""
import argparse
from collections import Counter
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import actual_execs, check, compile_contract, read_json
from cx_s40_strict_scoped_lifetime_cli import proof_contract as lifetime_contract
from cx_s40_strict_entry_abi_active_init_cli import (
    ENTRY_KEYS, ROW_KEYS, PARAM_KEYS, actual_elf_functions,
)


def observed_echo(report,path,positive):
    machine=report['normalProviderMachine'];entry=report['normalProgramEntryAbi']
    check(set(entry)==ENTRY_KEYS|{'hiddenResultEchoObserved'} and entry['generalAbiPending'] is True and
          entry['finalAdmission'] is False and entry['observed'] is positive,entry)
    mcounts=tuple(machine[k] for k in ('functions','instructions','bytes','stores','returns','destructorChecks',
                                      'callerRelocations','definitions','destinationEchoes'))
    counts=tuple(entry[k] for k in ('attempts','definitions','parameters','returns','directCalls','placedDecoded',
                                    'hiddenResultEchoObserved','hiddenResultEchoUnproved'))
    check(machine['sealed'] is positive and machine['observed'] is positive and machine['finalAdmission'] is False,machine)
    if not positive:
        check(machine['sealFailure']==machine['failure']=='no-provider-machine-seal' and mcounts==(0,)*9 and
              machine['providers']==[] and entry['failure']=='no-entry-abi' and counts==(0,)*8 and
              entry['mirInstructions']==0 and entry['rows']==[],(machine,entry))
        return []
    check(machine['sealFailure'] is None and machine['failure'] is None and
          mcounts==(3,29,83,8,3,11,8,5,3),machine)
    provider_rows=machine['providers']
    check(tuple(tuple(r[k] for k in ('symbol','return','lastStore','errorAlternative','enumBits','stores','destructorChecks'))
                for r in provider_rows)==((1,10,9,True,0,3,4),(2,10,9,True,1,3,4),(3,7,6,False,0,2,3)),provider_rows)
    rows=entry['rows']
    check(entry['failure'] is None and counts==(5,5,7,9,8,5,3,0) and
          len(rows)==5 and Counter(x['role'] for x in rows)=={'provider':3,'tag':1,'caller':1},entry)
    selected=report['selectedCallerAbi'];physical=report['physicalCallerAbi']
    check(physical['observed'] is True and physical['frameBytes']==96 and
          physical['callerBytes']==212 and physical['callerInstructions']==55 and physical['tagBytes']==10,physical)
    check({x['symbol'] for x in rows if x['role']=='provider'}=={x['symbol'] for x in provider_rows} and
          len({x['symbol'] for x in rows})==5,rows)
    for row in rows:
        role=row['role'];provider=role=='provider';caller=role=='caller'
        check(set(row)==ROW_KEYS|{'hiddenResultEcho'} and row['observed'] is True and row['failure'] is None and
              row['hiddenResultEcho'] is provider and row['size']>0 and row['mirInstructions']>0 and
              row['preserveMask']==0 and row['omitFramePointer'] is False,row)
        check(row['frameBytes']==(16 if provider else 96 if caller else 0) and
              row['returns']==(5 if caller else 1) and row['directCalls']==(8 if caller else 0),row)
        params=row['parameters']
        if caller:
            check(row['symbol']==selected['caller'] and params==[] and
                  (row['returnType'],row['returnParts'],row['returnRegister'])==(6,1,0),row)
        else:
            matching=[x for x in selected['rows'] if x['callee']==row['symbol']]
            check(matching and all(x['signature']==row['signature'] and x['provider'] is provider and
                  (x['returnType'],x['returnParts'],x['returnRegister'])==
                  (row['returnType'],row['returnParts'],row['returnRegister']) for x in matching),row)
            check(len(params)==(2 if provider else 1),row)
            first=params[0];source=matching[0]['firstParameter']
            check(set(first)==PARAM_KEYS and first['type']==13 and first['width']==source['pointerBytes']==8 and
                  first['reg']==7 and type(first['stack']) is int and first['stack']==0 and
                  (first['pass'],first['alias'],first['objectBytes'])==(source['pass'],source['alias'],source['objectBytes']),row)
            if provider:
                check((first['pass'],first['alias'],first['objectBytes'])==(1,2,24) and
                      params[1]=={'type':8,'width':8,'reg':6,'pass':0,'alias':0,'objectBytes':0,'stack':0} and
                      (row['returnType'],row['returnParts'],row['returnRegister'])==(0,0,255),row)
            else:
                check((row['returnType'],row['returnParts'],row['returnRegister'])==(3,1,0),row)
    check(sum(len(x['parameters']) for x in rows)==entry['parameters'] and sum(x['returns'] for x in rows)==entry['returns'] and
          sum(x['directCalls'] for x in rows)==entry['directCalls'] and sum(x['mirInstructions'] for x in rows)==entry['mirInstructions'] and
          sum(x['size'] for x in rows if x['role']=='provider')==machine['bytes'] and
          next(x['size'] for x in rows if x['role']=='caller')==physical['callerBytes'] and
          next(x['size'] for x in rows if x['role']=='tag')==physical['tagBytes'],entry)
    return actual_elf_functions(path,rows)


def proof_contract(out,sources,case):
    positive=case is None
    # The real new producer must preserve the previously checked scoped
    # source/Program/lifetime obligations, not copy historic receipt facts.
    detail=lifetime_contract(out,sources,case)
    report=read_json(out/'program.json')
    detail['normalProviderMachine']=report['normalProviderMachine']
    layout=report['normalProviderLayoutElf']
    if positive:
        check(layout['sealed'] is True and layout['observed'] is True and layout['imageReused'] is True and
              layout['sealFailure'] is None and layout['failure'] is None and
              tuple(layout[k] for k in ('placedItems','placedBytes','placedAlignment','decodedItems','decodedBytes','decodedAlignment',
                                        'roundtrips','elfBytes','groupChecks','decodedFunctions'))==
              (6,48,16,6,48,16,1,detail['objectBytes'],2,5),layout)
    else:
        check(layout['sealed'] is False and layout['observed'] is False and layout['imageReused'] is False,layout)
    detail['normalProviderLayoutElf']=layout
    detail['actualElfEntryFunctions']=observed_echo(report,out/'program.o',positive)
    detail['normalProgramEntryAbi']=report['normalProgramEntryAbi']
    return detail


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
        ledger.observe(label,'expected-refusal' if expected_rc==1 else 'pending','actual source-lowered result echo and preserved scoped ordinary report or genuine no-plan; no admission')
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
        (d/'result-echo-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    check(results['observe-positive']['rawObservation']['formalProof']['ruleGraph']==
          results['observe-unguarded']['rawObservation']['formalProof']['ruleGraph'],'actual rule graph mismatch')
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(totals=={'actualCliActions':2,'actualCompilerActions':2,'actualMetadataActions':4,
                   'actualExternalInvocations':8,'targetActions':0},totals)
    (d/'result-echo-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_RESULT_ECHO_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
