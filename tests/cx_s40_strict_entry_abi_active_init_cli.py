#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual same-program entry ABI and active result-initialization prerequisites."""
import argparse
import json
import os
import struct
import sys
from collections import Counter
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import actual_execs, check, compile_contract, read_json
from cx_s40_strict_provider_layout_elf_cli import proof_contract as prior_contract

ENTRY_KEYS={'observed','failure','attempts','definitions','parameters','returns','directCalls','mirInstructions',
            'placedDecoded','hiddenResultEchoUnproved','generalAbiPending','finalAdmission','rows'}
ROW_KEYS={'symbol','signature','role','observed','failure','linkage','binding','visibility','unwind','parameters',
          'returnType','returnParts','returnRegister','frameBytes','preserveMask','omitFramePointer','returns',
          'directCalls','mirInstructions','placedSymbol','decodedSymbol','section','offset','size'}
PARAM_KEYS={'type','width','reg','pass','alias','objectBytes','stack'}
INIT_COUNTS=('graphNodes','graphEdges','owners','initializedRegions','tagReads','guardEdges','payloadReads',
             'normalReturns','returnLiveOwners')
INIT_KEYS={'scopedActiveInitObserved','failure','exceptionalLifetimePending','finalAdmission',*INIT_COUNTS}


def actual_elf_functions(path,rows):
    raw=path.read_bytes();header=struct.unpack_from('<16sHHIQQQIHHHHHH',raw)
    shoff,shentsize,shnum=header[6],header[11],header[12]
    check(shentsize==64 and 0<shnum<=512 and shoff+64*shnum<=len(raw),path)
    sections=[struct.unpack_from('<IIQQQQIIQQ',raw,shoff+64*i) for i in range(shnum)]
    tables=[s for s in sections if s[1]==2];check(len(tables)==1,tables)
    t=tables[0];check(t[9]==24 and t[5]%24==0 and t[4]+t[5]<=len(raw) and 0<t[6]<shnum,t)
    st=sections[t[6]];check(st[1]==3 and st[4]+st[5]<=len(raw),st)
    strings=raw[st[4]:st[4]+st[5]];actual=[]
    for row in rows:
        n=row['decodedSymbol']
        check(type(n) is int and 0<n<t[5]//24,row)
        name,info,other,index,value,size=struct.unpack_from('<IBBHQQ',raw,t[4]+n*24)
        check(name<len(strings) and 0<index<shnum and info&15==2 and (info>>4)==(2 if row['role']=='tag' else 1),row)
        end=strings.find(b'\0',name);check(end>name,row)
        section=sections[index]
        check(section[1]==1 and section[2]&4 and not section[2]&1 and size==row['size']>0 and
              value==row['offset'] and value+size<=section[5] and section[4]+value+size<=len(raw),row)
        actual.append({'decodedSymbol':n,'elfName':strings[name:end].decode('utf-8'),'elfSection':index,
                       'placedSection':row['section'],'offset':value,'size':size,'elfBinding':info>>4,
                       'elfVisibility':other&3,'sourceSymbol':row['symbol'],'role':row['role']})
    check(len({x['decodedSymbol'] for x in actual})==5 and len({r['placedSymbol'] for r in rows})==5,actual)
    return actual


def active_init(row,positive):
    check(set(row)==INIT_KEYS and row['exceptionalLifetimePending'] is True and row['finalAdmission'] is False,row)
    counts=tuple(row[k] for k in INIT_COUNTS)
    if positive:
        check(row['scopedActiveInitObserved'] is True and row['failure'] is None and
              counts==(71,76,4,10,4,4,6,5,14),row)
    else:
        check(row['scopedActiveInitObserved'] is False and row['failure']=='no-active-init' and counts==(0,)*9,row)


def entry_contract(report,path,positive):
    entry=report['normalProgramEntryAbi'];check(set(entry)==ENTRY_KEYS and
          entry['generalAbiPending'] is True and entry['finalAdmission'] is False,entry)
    counts=tuple(entry[k] for k in ('attempts','definitions','parameters','returns','directCalls','placedDecoded','hiddenResultEchoUnproved'))
    rows=entry['rows']
    if not positive:
        check(entry['observed'] is False and entry['failure']=='no-entry-abi' and counts==(0,)*7 and
              entry['mirInstructions']==0 and rows==[],entry)
        return []
    check(entry['observed'] is True and entry['failure'] is None and counts==(5,5,7,9,8,5,3) and
          len(rows)==5 and Counter(x['role'] for x in rows)=={'provider':3,'tag':1,'caller':1},entry)
    selected=report['selectedCallerAbi'];physical=report['physicalCallerAbi']
    provider_symbols={x['symbol'] for x in report['normalProviderMachine']['providers']}
    check({x['symbol'] for x in rows if x['role']=='provider'}==provider_symbols and
          len({x['symbol'] for x in rows})==5,rows)
    pointer_types=set();scalar_types=set()
    for row in rows:
        check(set(row)==ROW_KEYS and row['observed'] is True and row['failure'] is None and
              all(type(row[x]) is int and row[x]>=0 for x in ('symbol','signature','linkage','binding','visibility','unwind',
                  'placedSymbol','decodedSymbol','section','offset','size')) and row['size']>0 and
              row['mirInstructions']>0 and row['preserveMask']==0 and row['omitFramePointer'] is False,row)
        params=row['parameters'];role=row['role']
        if role=='caller':
            check(row['symbol']==selected['caller'] and not params and row['frameBytes']==physical['frameBytes']==96 and
                  row['returnParts']==1 and row['returnRegister']==0 and row['returns']==5 and row['directCalls']==8,row)
        else:
            matching=[x for x in selected['rows'] if x['callee']==row['symbol']]
            check(matching and all(x['signature']==row['signature'] and x['provider'] is (role=='provider') and
                  (x['returnType'],x['returnParts'],x['returnRegister'])==(row['returnType'],row['returnParts'],row['returnRegister']) for x in matching),row)
            check(len(params)==(2 if role=='provider' else 1) and row['frameBytes']==0 and row['returns']==1 and row['directCalls']==0,row)
            first=params[0];actual=matching[0]['firstParameter']
            check(set(first)==PARAM_KEYS and first['width']==actual['pointerBytes']==8 and first['reg']==7 and
                  type(first['stack']) is int and first['stack']==0 and (first['pass'],first['alias'],first['objectBytes'])==
                  (actual['pass'],actual['alias'],actual['objectBytes']),row)
            pointer_types.add(first['type'])
            if role=='provider':
                second=params[1];scalar_types.add(second['type'])
                check(set(second)==PARAM_KEYS and second['width']==8 and second['reg']==6 and
                      second['pass']==second['alias']==second['objectBytes']==0 and type(second['stack']) is int and second['stack']==0 and
                      row['returnType']==0 and row['returnParts']==0 and row['returnRegister']==255,row)
            else:
                check(row['returnType']==3 and row['returnParts']==1 and row['returnRegister']==0,row)
    check(len(pointer_types)==len(scalar_types)==1 and pointer_types!=scalar_types,rows)
    check(sum(len(x['parameters']) for x in rows)==entry['parameters'] and sum(x['returns'] for x in rows)==entry['returns']
          and sum(x['directCalls'] for x in rows)==entry['directCalls'] and
          sum(x['mirInstructions'] for x in rows)==entry['mirInstructions'] and
          sum(x['size'] for x in rows if x['role']=='provider')==report['normalProviderMachine']['bytes'] and
          next(x['size'] for x in rows if x['role']=='tag')==physical['tagBytes'] and
          next(x['size'] for x in rows if x['role']=='caller')==physical['callerBytes'],entry)
    return actual_elf_functions(path,rows)


def proof_contract(out,sources,case):
    positive=case is None
    detail=prior_contract(out,sources,case)
    report=read_json(out/'program.json');units=report['siteObservations']
    active_init(units[0]['activeInitializationOwnership'],False)
    active_init(units[1]['activeInitializationOwnership'],positive)
    detail['providerActiveInitializationOwnership']=units[0]['activeInitializationOwnership']
    detail['callerActiveInitializationOwnership']=units[1]['activeInitializationOwnership']
    detail['normalProgramEntryAbi']=report['normalProgramEntryAbi']
    detail['actualElfEntryFunctions']=entry_contract(report,out/'program.o',positive)
    return detail


def run_source(ledger, trace_tool, cx, cxc, sdk, sources, include, provider_header, provider, harness, label, reason, origin=None):
    d=origin if origin is not None else ledger.directory;out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict','observe',*sources,'--cxc',cxc,'--out',out,'--include',include]
    if reason is not None:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    expected=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr',
                                     'compiler.stdout','compiler.stderr','program.json','program.o')]
    expected_rc=3
    expected_status='pending'
    inputs=[trace_tool,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,provider,include]
    if origin is not None:
        row=ledger.retain(label,wrapped,inputs=inputs,outputs=expected,expected_rc=expected_rc)
    else:
        row=ledger.run(label,wrapped,inputs=inputs,outputs=expected,expected_rc=expected_rc,timeout=180)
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
        ledger.observe(label,'expected-refusal' if expected_rc==1 else 'pending','actual entry ABI and scoped active-init prerequisites; no final admission')
        print(label,expected_status,expected_rc,row['elapsedNs'],flush=True)
        return {'status':expected_status,'receipt':str(out/'receipt.json'),'actualExecs':seen,
                'compileActions':1,'discoveryActions':2,'rawObservation':detail}
    except Exception as ex:
        ledger.observe(label,'observer-failed',str(ex));raise




def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('cx','cxc','cxc-source','cx-source','receipts'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--resume-from',type=Path,help='retain real positive; run missing no-plan only')
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cxc_source=a.cxc_source.resolve(strict=True);cx_source=a.cx_source.resolve(strict=True)
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    origin=a.resume_from.resolve(strict=True) if a.resume_from else None
    ledger=ActionLedger(a.receipts,resume_from=origin);d=ledger.directory
    if origin is not None:
        old=read_json(origin/'formal-actions.json')['actions']
        check(list(old)==['observe-positive'] and old['observe-positive']['rc']==3 and
              old['observe-positive']['status']=='observer-failed',old)
    trace_tool=Path('/usr/bin/strace').resolve(strict=True);src=cxc_source/'dev/tests/fixtures/native_expected_return'
    provider=(src/'provider.cpp').resolve(strict=True);provider_header=(src/'provider.hpp').resolve(strict=True)
    include=(cx_source/'src/runtime').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    for label,name,case in [('observe-positive','consumer.cpp',None),('observe-unguarded','unguarded-caller.cpp','no-plan')]:
        results[label]=run_source(ledger,trace_tool,cx,cxc,sdk,[provider,(src/name).resolve(strict=True)],
                                  include,provider_header,provider,harness,label,case,origin if label=='observe-positive' else None)
        (d/'entry-abi-active-init-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    check(results['observe-positive']['rawObservation']['formalProof']['ruleGraph']==
          results['observe-unguarded']['rawObservation']['formalProof']['ruleGraph'],'actual rule graph mismatch')
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),'targetActions':0}
    check(totals=={'actualCliActions':2,'actualCompilerActions':2,'actualMetadataActions':4,
                   'actualExternalInvocations':8,'targetActions':0},totals)
    (d/'entry-abi-active-init-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_ENTRY_ABI_ACTIVE_INIT_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
