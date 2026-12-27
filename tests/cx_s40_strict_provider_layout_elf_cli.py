#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinal6 placed/decoded ELF and independent scoped no-unwind observation."""
import argparse
import json
import os
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import (
    OBLIGATIONS, actual_execs, check, compile_contract, elf_object, read_json,
)
from cx_s40_strict_native_v2_integration_cli import (
    EDGES, REQUIREMENTS, REVISIONS, inspect_next, query,
)
from cx_s40_strict_provider_layout_source_cli import KEYS, refused_layout

LAYOUT_NAMES=('s40_expected_return_layout','s40_duplicate_layout')
LAYOUT_VALUES=(24,8,16,8,16,8)
PHYSICAL_KEYS={'sealed','sealFailure','observed','failure','sourceSymbol','placedObjectSymbol',
               'decodedObjectSymbol','placedItems','placedBytes','placedAlignment','decodedItems',
               'decodedBytes','decodedAlignment','roundtrips','elfBytes','groupChecks',
               'decodedFunctions','imageReused','finalAdmission'}
PHYSICAL_COUNTS=('placedItems','placedBytes','placedAlignment','decodedItems','decodedBytes',
                 'decodedAlignment','roundtrips','elfBytes','groupChecks','decodedFunctions')
NO_UNWIND_KEYS={'scopedNoUnwindObserved','failure','definitions','placedLowirInstructions','directCalls',
                'providerDestructorChecks','callerDestructorChecks','initializationLifetimePending','finalAdmission'}


def actual_elf_layout(path, mutation):
    """Read actual ELF section/symbol data independently; never execute it."""
    extent=elf_object(path);raw=path.read_bytes()
    fields=struct.unpack_from('<16sHHIQQQIHHHHHH',raw)
    shoff,shentsize,shnum=fields[6],fields[11],fields[12]
    check(shentsize==64 and 1<=shnum<=512 and shoff+shnum*64<=extent,(path,shoff,shentsize,shnum))
    sections=[struct.unpack_from('<IIQQQQIIQQ',raw,shoff+64*i) for i in range(shnum)]
    found={}
    for section in sections:
        if section[1]!=2:continue # SHT_SYMTAB only
        _,_,_,_,offset,size,link,_,_,entsize=section
        check(entsize==24 and size%24==0 and offset+size<=extent and 0<link<len(sections),section)
        st=sections[link];check(st[1]==3 and st[4]+st[5]<=extent,st)
        strings=raw[st[4]:st[4]+st[5]]
        for j in range(size//24):
            name,info,other,index,value,bytes_=struct.unpack_from('<IBBHQQ',raw,offset+j*24)
            check(name<len(strings),(path,name))
            end=strings.find(b'\0',name);check(end>=name,(path,name))
            text=strings[name:end].decode('utf-8')
            if text not in LAYOUT_NAMES:continue
            check(text not in found and info&15==1 and 0<index<len(sections) and bytes_==48,(text,info,index,bytes_))
            data=sections[index]
            check(data[1]==1 and data[2]&2 and not data[2]&1 and data[8]>=16 and
                  value%16==0 and value+bytes_<=data[5] and data[4]+value+bytes_<=extent,(text,data,value))
            values=struct.unpack_from('<6Q',raw,data[4]+value)
            found[text]={'symbolTableIndex':j,'section':index,'offset':value,'bytes':bytes_,
                         'sectionAlignment':data[8],'values':list(values)}
    expected={LAYOUT_NAMES[0]:list((8,24,*LAYOUT_VALUES[2:]) if mutation=='layout-query-order' else LAYOUT_VALUES)}
    if mutation=='duplicate-provider-layout-source':expected[LAYOUT_NAMES[1]]=list(LAYOUT_VALUES)
    check({k:v['values'] for k,v in found.items()}==expected,found)
    return extent,found


def graph_contract(graph):
    check(graph['schema']=='cxc.native-formal-rule-graph.v2' and graph['scope']=='native.expected.normal-caller.v1'
          and graph['registryRevision']==3,graph)
    rows=graph['rules'];check(tuple(x['id'] for x in rows)==OBLIGATIONS,rows)
    for i,row in enumerate(rows):
        check(set(row)=={'id','implementation','prerequisites','requirements','invalidatedBy','diagnostics'} and
              row['implementation']==('active' if i<7 else 'pending') and
              row['prerequisites']==[OBLIGATIONS[x] for x in EDGES[i]] and row['requirements']==list(REQUIREMENTS[i]) and
              row['invalidatedBy']==list(REVISIONS[i]) and row['diagnostics']==(['CXN0001','CXN1003'] if i in (7,9) else ['CXN0001']),row)
    check(graph['diagnosticCategories']==[
        {'code':'CXN0001','category':'unsupported','meaning':'required proof unavailable or outside checked scope'},
        {'code':'CXN1003','category':'possibly-uninitialized-read','meaning':'possibly uninitialized scalar read'},
    ],graph)


def no_unwind(row, observed):
    check(set(row)==NO_UNWIND_KEYS and row['scopedNoUnwindObserved'] is observed and
          row['initializationLifetimePending'] is True and row['finalAdmission'] is False,row)
    counts=tuple(row[k] for k in ('definitions','placedLowirInstructions','directCalls','providerDestructorChecks','callerDestructorChecks'))
    if observed:
        check(row['failure'] is None and counts[0]==5 and counts[1]>0 and counts[2:]==(8,11,12),row)
    else:
        check(row['failure']=='no-closed-program' and counts==(0,)*5,row)


def proof_contract(out,sources,case):
    report=read_json(out/'program.json')
    check(report['schema']=='cxc.lowir-program-facts.v1' and report['stage']=='preopt-program-facts' and
          report['factsSchema']=='cxc.lowir-facts.v1' and report['ok'] is True and report['complete'] is False and
          report['sources']==list(map(str,sources)) and report['optimizationChanged'] is False and
          report['requested']==report['loweringDevice']=='cpu' and report['target']=='linux',report)
    proof=report['formalProof'];rows=proof['obligations']
    positive=case is None;no_plan=case=='no-plan';source_valid=positive or no_plan
    expected_status='observed' if positive else 'not-applicable' if no_plan else 'refused'
    check(proof['schema']=='cxc.native-formal-observation.v1' and proof['scope']=='native.expected.normal-caller.v1' and
          proof['finalAdmission'] is False and proof['status']==expected_status and
          tuple(x['id'] for x in rows)==OBLIGATIONS,proof)
    expected_states=('observed',)*7 if positive else ('not-run',)*7 if no_plan else ('observed',)*6+('refused',)
    expected_reasons=(None,)*7 if positive else ('scope-not-selected',)+('prior-obligation',)*6 if no_plan else (None,)*6+(case,)
    check(tuple(x['state'] for x in rows)==expected_states+('pending',)*3 and
          tuple(x['reason'] for x in rows)==expected_reasons+('outside-bounded-observation',)*2+('ordinary-observation-only',),rows)
    graph=proof['ruleGraph'];graph_contract(graph)
    units=report['siteObservations'];check(len(units)==2,units)
    source=units[0]['providerLayoutSource'];consumer=units[1]['providerLayoutSource']
    check(set(source)==KEYS and source['finalAdmission'] is False,source)
    # Source/preopt evidence is distinct from placed/decoded final proof.
    if source_valid:
        check(source['sourceObserved'] is True and source['sourceFailure'] is None and source['symbol']==0 and
              source['line']==4 and source['column']==12 and source['queries']==6 and source['values']==list(LAYOUT_VALUES) and
              source['preoptObserved'] is True and source['preoptFailure'] is None and source['items']==6 and
              source['bytes']==48 and source['alignment']==16,source)
    else:refused_layout(source,case)
    refused_layout(consumer,'no-provider-layout-source')
    machine=report['normalProviderMachine']
    check(machine['observed'] is (not no_plan),machine)
    physical=report['normalProviderLayoutElf']
    check(set(physical)==PHYSICAL_KEYS and physical['observed'] is positive and physical['sealed'] is positive and
          physical['imageReused'] is positive and physical['finalAdmission'] is False,physical)
    extent,objects=actual_elf_layout(out/'program.o',case)
    counts=tuple(physical[x] for x in PHYSICAL_COUNTS)
    if positive:
        check(physical['sealFailure'] is None and physical['failure'] is None and
              physical['sourceSymbol']==source['symbol'] and all(type(physical[k]) is int and physical[k]>=0
              for k in ('placedObjectSymbol','decodedObjectSymbol')) and
              counts==(6,48,16,6,48,16,1,extent,2,5),physical)
    else:
        check(counts==(0,)*len(PHYSICAL_COUNTS) and
              isinstance(physical['sealFailure'],str) and physical['sealFailure'] and
              isinstance(physical['failure'],str) and physical['failure'],physical)
        if not no_plan:check(physical['sealFailure']==physical['failure']==case,physical)
    no_unwind(units[0]['closedNoUnwind'],False)
    no_unwind(units[1]['closedNoUnwind'],not no_plan)
    return {'objectBytes':extent,'actualElfLayoutObjects':objects,'formalProof':proof,'providerLayoutSource':source,
            'consumerLayoutSource':consumer,'normalProviderLayoutElf':physical,'normalProviderMachine':machine,
            'providerNoUnwind':units[0]['closedNoUnwind'],'callerNoUnwind':units[1]['closedNoUnwind']}


def run_source(ledger, trace_tool, cx, cxc, sdk, sources, include, provider_header, provider, harness, label, reason):
    d=ledger.directory;out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict','observe',*sources,'--cxc',cxc,'--out',out,'--include',include]
    if reason is not None:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    expected=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr',
                                     'compiler.stdout','compiler.stderr','program.json','program.o')]
    expected_rc=1 if reason in ('layout-query-order','duplicate-provider-layout-source') else 3
    expected_status='refused' if expected_rc==1 else 'pending'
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
        ledger.observe(label,'expected-refusal' if expected_rc==1 else 'pending','actual placed/decoded ELF proof or genuine scoped refusal; no admission')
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
    consumer=(src/'consumer.cpp').resolve(strict=True);wrong=(src/'wrong-layout-order.cpp').resolve(strict=True)
    duplicate=(src/'duplicate-layout-object.cpp').resolve(strict=True)
    unguarded=(src/'unguarded-caller.cpp').resolve(strict=True)
    raw=provider.read_bytes()
    a=b'sizeof(cxrt::DispatchResult),alignof(cxrt::DispatchResult)'
    b=b'alignof(cxrt::DispatchResult),sizeof(cxrt::DispatchResult)'
    check(raw.count(a)==1 and wrong.read_bytes()==raw.replace(a,b,1),wrong)
    start=raw.index(b'extern "C" const unsigned long s40_expected_return_layout[6]')
    end=raw.index(b'};\n',start)+3
    check(duplicate.read_bytes()==b'// SPDX-License-Identifier: Apache-2.0\n#include "provider.cpp"\n'+
          raw[start:end].replace(b's40_expected_return_layout',b's40_duplicate_layout',1),duplicate)
    include=(cx_source/'src/runtime').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    cases=[
        ('observe-positive',provider,consumer,None),
        ('observe-layout-wrong-order',wrong,consumer,'layout-query-order'),
        ('observe-layout-duplicate',duplicate,consumer,'duplicate-provider-layout-source'),
        ('observe-unguarded',provider,unguarded,'no-plan'),
    ]
    for label,source,caller,reason in cases:
        results[label]=run_source(ledger,trace_tool,cx,cxc,sdk,[source,caller],include,
                                  provider_header,provider,harness,label,reason)
        (d/'provider-layout-elf-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    positive=results['observe-positive']['rawObservation']['formalProof'];graph=positive['ruleGraph']
    check(all(x['rawObservation']['formalProof']['ruleGraph']==graph for x in results.values()),'actual rule graph mismatch')
    states={x['id']:x['state'] for x in positive['obligations']}
    ready=[r['id'] for r in graph['rules'] if states[r['id']]=='pending' and all(states[p]=='observed' for p in r['prerequisites'])]
    receipt=d/'observe-positive-task/receipt.json'
    results['inspect-positive-next']=query(ledger,trace_tool,cx,'inspect-positive-next',
        ['strict','inspect',receipt,'--next'],3,[receipt],
        [d/(x[0]+'-task') for x in cases],lambda p:inspect_next(p,receipt,'ready',ready))
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(totals=={'actualCliActions':5,'actualCompilerActions':4,'actualMetadataActions':8,
                  'actualExternalInvocations':17,'targetActions':0},totals)
    (d/'provider-layout-elf-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_PROVIDER_LAYOUT_ELF_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
