#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One real closed grouped expected Strict admission, internal link and same-object target."""
import argparse
from collections import Counter
import struct
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode=True


def check(ok,message):
    if not ok:raise AssertionError(message)


def read_json(p):
    return json.loads(p.read_bytes())


def ownership_contract(own,obj,sources,summary,machine,physical):
    check(own['schema']=='cxc.native-grouped-expected-ownership.v1' and
          own['scope']=='grouped-expected-closed-program-v1' and own['accepted'] is True and
          own['target']=='linux-x64' and own['cxxEdition']==23 and own['exceptionProfile']=='no-language-eh' and
          own['bodySafety']=='proved-closed-source' and own['fullStrict'] is False and
          own['object']==str(obj) and own['objectBytes']==obj.stat().st_size and
          own['sources']==list(map(str,sources)),own)
    funcs=own['functions'];edges=own['edges'];owners=own['owners'];reads=own['reads'];layout=own['layout'];work=own['work']
    check(len(funcs)==5 and [r['role'] for r in funcs]==['provider']*3+['caller','tag'] and
          [r['unitIndex'] for r in funcs]==[0,0,0,1,1],funcs)
    for key in ('symbolId','placedSymbol','decodedSymbol','name'):
        check(len({r[key] for r in funcs})==5,funcs)
    f={r['symbolId']:r for r in funcs};caller,tag=funcs[3:];pid={r['symbolId'] for r in funcs[:3]}
    check(own['callerSymbol']==caller['symbolId'] and caller['name']=='main',own)
    check(len(edges)==8 and len({r['callId'] for r in edges})==8 and Counter(r['role'] for r in edges)=={'provider':4,'tag':4},edges)
    check(len(owners)==4 and [r['ordinal'] for r in owners]==list(range(4)) and len({r['slotId'] for r in owners})==4,owners)
    check(set(r['provider'] for r in owners)==pid,owners)
    for owner in owners:
        related=[r for r in edges if r['slotId']==owner['slotId']]
        check(len(related)==2 and {r['role']:r['callee'] for r in related}=={'provider':owner['provider'],'tag':tag['symbolId']} and
              all(r['caller']==caller['symbolId'] and r['signatureId']==f[r['callee']]['signatureId'] for r in related),related)
    check(len(reads)==6 and len({r['instructionId'] for r in reads})==6,reads)
    for owner in owners:
        related=[r for r in reads if r['slotId']==owner['slotId']]
        expected=[(0,8,1)] if owner['ordinal']<2 else [(0,1,0),(8,8,0)]
        check(sorted((r['offset'],r['width'],r['guardBit']) for r in related)==expected and
              all(r['caller']==caller['symbolId'] and r['callee']==owner['provider'] and r['tag']==tag['symbolId'] for r in related),related)
    check((layout['items'],layout['bytes'],layout['alignment'])==(6,48,16),layout)
    expected_work={'translationUnits':2,'functions':5,'edges':8,'crossUnitEdges':4,'owners':4,'reads':6,
                   'providerPendingMask':15,'callerPendingMask':7,'pendingRowsDischarged':7,
                   'genericMachineFunctions':physical['GenericFunctions'],'genericMachineInstructions':physical['GenericInstructions'],
                   'genericMachineBytes':physical['GenericBytes'],'mirInstructions':machine['MirInstructions'],
                   'abiFunctions':machine['AbiFunctions'],'abiCalls':machine['AbiCalls'],'abiParameters':machine['AbiParameters'],
                   'abiReturns':machine['AbiReturns'],'abiRegisterArguments':machine['RegisterArguments'],
                   'abiStackArguments':0,'controlHypotheses':physical['ControlHypotheses'],'providerEchoes':physical['ProviderEchoes'],
                   'retainedFunctions':machine['Retained'],'prunedFunctions':machine['Pruned']}
    check(work==expected_work,work)
    raw=obj.read_bytes();check(len(raw)==own['objectBytes'] and raw[:6]==bytes((127,69,76,70,2,1)),obj)
    h=struct.unpack_from('<16sHHIQQQIHHHHHH',raw);check((h[1],h[2])==(1,62),h)
    shoff,shentsize,shnum=h[6],h[11],h[12]
    check(shentsize==64 and 0<shnum<=512 and shoff+64*shnum<=len(raw),h)
    sections=[struct.unpack_from('<IIQQQQIIQQ',raw,shoff+64*i) for i in range(shnum)]
    tables=[s for s in sections if s[1]==2];check(len(tables)==1,tables)
    t=tables[0];check(t[9]==24 and t[5]%24==0 and t[4]+t[5]<=len(raw) and 0<t[6]<shnum,t)
    st=sections[t[6]];check(st[1]==3 and st[4]+st[5]<=len(raw),st)
    strings=raw[st[4]:st[4]+st[5]]
    def decode(id):
        check(type(id) is int and 0<id<t[5]//24,id)
        name,info,other,index,value,size=struct.unpack_from('<IBBHQQ',raw,t[4]+24*id)
        check(0<index<shnum and name<len(strings),id)
        end=strings.find(bytes((0,)),name);check(end>name,id)
        section=sections[index]
        check(section[1]==1 and value+size<=section[5] and section[4]+value+size<=len(raw),id)
        return strings[name:end].decode('utf-8'),info,index,value,size,section
    result=[]
    for row in funcs:
        name,info,index,value,size,section=decode(row['decodedSymbol'])
        check(name==row['name'] and info&15==2 and info>>4==(2 if row['role']=='tag' else 1) and
              section[2]&4 and not section[2]&1 and size>0,row)
        result.append({'symbolId':row['symbolId'],'decodedSymbol':row['decodedSymbol'],'name':name,
                       'section':index,'offset':value,'bytes':size})
    check(sum(r['bytes'] for r in result)==work['genericMachineBytes'],result)
    name,info,index,value,size,section=decode(layout['decodedSymbol'])
    check(name=='s40_expected_return_layout' and info&15==1 and section[2]&2 and not section[2]&1 and
          size==48 and section[8]>=16 and value%16==0,layout)
    values=list(struct.unpack_from('<6Q',raw,section[4]+value))
    check(values==[24,8,16,8,16,8],values)
    return {'functions':result,'layout':{'name':name,'decodedSymbol':layout['decodedSymbol'],'section':index,
            'offset':value,'bytes':size,'values':values},'objectBytes':len(raw)}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('cx','cxc','cxc-source','cx-source','prior','receipts'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--resume-from',type=Path)
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx_source=a.cx_source.resolve(strict=True);cxc_source=a.cxc_source.resolve(strict=True)
    prior=a.prior.resolve(strict=True);old=read_json(prior)
    sys.path.insert(0,str(cx_source/'tests'))
    from cx_s40_formal_native_integration_cli import actual_execs
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    fixture=cxc_source/'dev/tests/fixtures/native_expected_return'
    sources=[(fixture/'provider.cpp').resolve(strict=True),(fixture/'consumer.cpp').resolve(strict=True)]
    provider_header=(fixture/'provider.hpp').resolve(strict=True)
    include=(cx_source/'src/runtime').resolve(strict=True)
    error_header=include/'dispatch_error.hpp';limits_header=include/'dispatch_limits.hpp'
    check(old['schema']=='cx.strict.group-task.v1' and old['status']=='pending' and old['compilerExit']==1 and
          old['sources']==list(map(str,sources)) and old['fullStrict'] is False and old['finalAdmission'] is False,old)
    old_diags=old['safety']['diagnostics'];check(old_diags,old_diags)
    first=old_diags[0]
    check(len(old_diags)==10 and (Path(first['file']),first['line'],first['column'],first['code'])==(sources[0],11,48,'CXN0001') and
          first['message']=='grouped expected provider whole-source role verified; physical, ABI, initialization and full Program proof remain unsupported',first)
    prior_counts=old['safety']['summary']
    check(tuple(prior_counts[k] for k in ('groupedExpectedProviderDeclarationWitnesses',
          'groupedExpectedCallerDeclarationWitnesses','groupedExpectedEnumDeclarations',
          'groupedExpectedEnumEnumerators','groupedExpectedRecordDeclarations','groupedExpectedRecordFields',
          'groupedExpectedRecordBytes'))==(1,1,2,4,2,4,32),prior_counts)
    ledger=ActionLedger(a.receipts,resume_from=a.resume_from)
    d=a.resume_from.resolve(strict=True) if a.resume_from else ledger.directory
    out=d/'expected-task';trace=d/'expected.trace'
    tracer=Path('/usr/bin/strace').resolve(strict=True)
    argv=[cx,'strict','check',*sources,'--cxc',cxc,'--out',out,'--edition','23','--include',include,'--no-exceptions','--json']
    wrapped=[tracer,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192','-e','trace=execve,execveat,connect','-o',trace,*argv]
    raw_names=('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr','compiler.stdout','compiler.stderr','safety.jsonl')
    obj=out/'combined.obj';ownership=out/'ownership.json'
    expected=[trace,*[out/x for x in raw_names],obj,ownership]
    absent=[]
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    inputs=[tracer,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,include,prior]
    if a.resume_from:
        row=ledger.retain('expected',wrapped,inputs=inputs,outputs=expected,absent=absent,expected_rc=0)
    else:
        row=ledger.run('expected',wrapped,inputs=inputs,outputs=expected,absent=absent,expected_rc=0,timeout=180)
    try:
        receipt=read_json(out/'receipt.json')
        check(receipt==read_json(d/'expected.stdout') and receipt['schema']=='cx.strict.group-task.v1' and
              receipt['operation']=='check' and receipt['groupScope']=='grouped-expected-closed-program-v1' and
              receipt['exceptionProfile']=='no-language-eh' and
              receipt['status']=='verified-scoped' and receipt['exitCode']==0 and receipt['compilerExit']==0 and
              receipt['sources']==list(map(str,sources)) and receipt['directory']==str(out) and
              receipt['fullStrict'] is False and receipt['scopedStrictAccepted'] is True and
              receipt['finalAdmission'] is False and receipt['compilerActions']==1 and receipt['discoveryActions']==2,receipt)
        probes=[[str(cxc),'--backend=native','--version','--json'],
                [str(cxc),'sdk','inspect','--root',str(sdk),'--target','linux-x64','--json','--component','freestanding-runtime']]
        compiler=[str(cxc),'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
                  '--sysroot='+str(sdk/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-fno-exceptions',
                  '-nostdinc','-nostdinc++','-O0','-I'+str(include),'--strict','--strict-program',
                  '--safety-report='+str(out/'safety.jsonl'),'--ownership-facts='+str(out/'ownership.json'),
                  '-c',*map(str,sources),'-o',str(out/'combined.obj')]
        seen=actual_execs(trace)
        check(len(seen)==4 and seen[0]['path']==str(cx) and seen[0]['argv']==list(map(str,argv)) and
              all(x['path']==str(cxc) and x['syscall']=='execveat' and x['fd']>=3 and
                  x['environment']==['LC_ALL=C','NO_COLOR=1'] for x in seen[1:]) and
              [x['argv'] for x in seen[1:]]==probes+[compiler],seen)
        check([x['role'] for x in receipt['discovery']]==['version','sdk'] and
              [x['argv'] for x in receipt['discovery']]==probes and
              all(x['exitCode']==x['launchResult']==0 for x in receipt['discovery']) and
              receipt['argv']==receipt['compilerAction']['argv']==compiler and
              receipt['compilerAction']['exitCode']==0 and receipt['compilerAction']['launchResult']==0,receipt)
        check(receipt['sdkRoot']==receipt['selectedSdk']==str(sdk) and receipt['sysroot']==str(sdk/'sysroot'),receipt)
        check(receipt['raw']['object']==str(out/'combined.obj') and receipt['raw']['safety']==str(out/'safety.jsonl') and
              receipt['raw']['ownership']==str(out/'ownership.json') and receipt['ownership']==read_json(ownership) and 'formalProof' not in receipt and
              not any(x.exists() for x in absent),receipt)
        events=[json.loads(x) for x in (out/'safety.jsonl').read_text().splitlines() if x]
        policy,summary=events[0],events[-1];discharged=events[1:-1];diags=[]
        check(policy['kind']=='policy' and summary['kind']=='summary' and policy['cxxEdition']==23 and
              policy['schema']=='cxc.native.safety.v1' and policy['fullStrict'] is False and
              receipt['safety']=={'policy':policy,'summary':summary,'diagnostics':diags,'discharged':discharged},receipt)
        keys=('groupedExpectedProviderDeclarationWitnesses','groupedExpectedCallerDeclarationWitnesses',
              'groupedExpectedEnumDeclarations','groupedExpectedEnumEnumerators','groupedExpectedRecordDeclarations',
              'groupedExpectedRecordFields','groupedExpectedRecordBytes')
        counts={k:summary[k] for k in keys}
        check(all(type(v) is int for v in counts.values()) and tuple(counts.values())==(1,1,2,4,2,4,32),counts)
        independent={k:summary[k] for k in ('groupedIndependentRecordDeclarations',
                           'groupedIndependentRecordFields','groupedIndependentRecordBytes')}
        check(tuple(independent.values())==(2,8,64),independent)
        inert={k:summary[k] for k in ('groupedInertTemplateDeclarations','groupedInertAliasDeclarations')}
        check(tuple(inert.values())==(84,4),inert)
        names=('StorageDeclarations','StorageMembers','UnexpectedPrimaries','UnexpectedGuides','UnexpectedSelections',
               'PrimaryDeclarations','PrimaryConstraints','VoidForwardObserved','VoidForwardDeclarations',
               'DeclarationAliases','AliasPrototypes','IdentityAssertions','LayoutObjects','LayoutQueries')
        grouped_provider={'groupedExpectedProvider'+k:summary['groupedExpectedProvider'+k] for k in names}
        check(all(type(v) is int for v in grouped_provider.values()) and
              tuple(grouped_provider.values())==(1,2,1,1,2,1,2,1,1,2,2,1,1,6),grouped_provider)
        # The existing single-TU declaration/runtime fields must not gain
        # admission through this grouped declaration-only witness.
        old_provider={'expectedProvider'+k:summary['expectedProvider'+k] for k in
                      (*names[2:],'SourceFunctions','SourceReturns','SourceErrors','SourceValues')}
        check(all(v==0 for v in old_provider.values()),old_provider)
        source_status={'status':summary['groupedExpectedProviderSourceStatus'],
                       'failure':summary['groupedExpectedProviderSourceFailure'],
                       'demandObserved':summary['groupedExpectedProviderSourceDemandObserved']}
        check(source_status=={'status':'verified-pending','failure':None,'demandObserved':True},source_status)
        source_names=('Definitions','Roles','ExternalProviders','RootDemands','MemberDemands',
                      'DistinctDemands','Lists','Functions','Returns','Errors','Values','GuardTrapEdges')
        source_counts={'groupedExpectedProviderSource'+k:summary['groupedExpectedProviderSource'+k] for k in source_names}
        check(all(type(v) is int for v in source_counts.values()) and
              tuple(source_counts.values())==(3,12,0,3,3,5,3,3,3,2,1,0),source_counts)
        runtime={k:summary[k] for k in ('enumDeclarationChecks','enumEnumeratorChecks','enumParameterChecks',
            'enumAbiParameterChecks','enumArgumentChecks','enumComparisonChecks','enumLowirComparisons',
            'wideRecordLayoutChecks','wideRecordLifetimeChecks','wideRecordEnumFields','wideRecordU64Fields',
            'wideRecordReads','wideRecordWrites','wideRecordEnumRegions','wideRecordU64Regions')}
        check(all(type(v) is int and v==0 for v in runtime.values()),runtime)
        collection={k:summary['groupedExpectedDiagnosticCollection'+k] for k in
                    ('ProviderPending','CallerAttempted','CallerSourceChecked','LoweredUnits')}
        check(all(collection[k] is True for k in ('ProviderPending','CallerAttempted','CallerSourceChecked')) and
              type(collection['LoweredUnits']) is int and collection['LoweredUnits']==2 and
              type(summary['groupedExpectedProviderSourcePendingRows']) is int and
              summary['groupedExpectedProviderSourcePendingRows']==4,(collection,summary))
        check(summary['accepted'] is True and summary['objectBytes']==obj.stat().st_size and
              all(summary[k] is True for k in ('validatedLowIR','validatedMachine','validatedObject','validatedABI')) and
              summary['groupedExpectedFinalAdmission'] is True and
              summary['groupedExpectedFinalAdmissionScope']=='grouped-expected-closed-program-v1' and
              type(summary['groupedExpectedDischargedSourceRows']) is int and summary['groupedExpectedDischargedSourceRows']==7 and
              type(summary['groupedExpectedDischargedPendingRows']) is int and summary['groupedExpectedDischargedPendingRows']==10 and
              summary['groupedExpectedDischargedStageClasses']==['preopt','machine','physical'],summary)
        check(discharged==[dict(x,kind='discharged') for x in old_diags[:7]],discharged)
        # Exact typed caller declaration bundle, with no fictitious CTAD.
        caller_names=('StorageDeclarations','StorageMembers','UnexpectedPrimaries','UnexpectedGuides',
                      'UnexpectedSelections','PrimaryDeclarations','PrimaryConstraints','VoidForwardObserved',
                      'VoidForwardDeclarations','DeclarationAliases','AliasPrototypes')
        caller_decls={'groupedExpectedCaller'+k:summary['groupedExpectedCaller'+k] for k in caller_names}
        check(all(type(v) is int for v in caller_decls.values()) and
              tuple(caller_decls.values())==(1,2,1,1,0,1,2,1,1,2,2),caller_decls)
        caller_status={'status':summary['groupedExpectedCallerSourceStatus'],
                       'failure':summary['groupedExpectedCallerSourceFailure'],
                       'demandObserved':summary['groupedExpectedCallerSourceDemandObserved']}
        check(caller_status=={'status':'verified-pending','failure':None,'demandObserved':True},caller_status)
        caller_source_names=('Definitions','Roles','ExternalProviders','RootDemands','MemberDemands',
                             'DistinctDemands','Lists','GuardTrapEdges','Functions','Owners','Guards','Reads','Returns')
        caller_counts={'groupedExpectedCallerSource'+k:summary['groupedExpectedCallerSource'+k] for k in caller_source_names}
        check(all(type(v) is int for v in caller_counts.values()) and
              tuple(caller_counts.values())==(1,10,3,6,2,6,3,2,1,4,4,6,5),caller_counts)
        candidate={k:summary['groupedExpectedCandidate'+k] for k in
                   ('Attempted','ProviderCaptured','CallerCaptured','BridgeObserved','PreoptObserved')}
        check(all(v is True for v in candidate.values()),candidate)
        check(summary['groupedExpectedCandidateFailure'] is None,summary)
        candidate_counts={k:summary['groupedExpectedCandidate'+k] for k in
                          ('ProviderDefinitions','CallerDefinitions','Owners','Reads','Calls')}
        check(all(type(v) is int for v in candidate_counts.values()) and
              tuple(candidate_counts.values())==(3,2,4,6,8),candidate_counts)
        check(type(summary['groupedExpectedCallerSourcePendingRows']) is int and
              summary['groupedExpectedCallerSourcePendingRows']==3,summary)
        machine={k:summary['groupedExpectedCandidateMachine'+k] for k in ('Attempted','Completed','Failure')}
        check(machine=={'Attempted':True,'Completed':True,'Failure':None},machine)
        machine_names=('AbiFunctions','AbiCalls','AbiParameters','AbiReturns','RegisterArguments',
                       'StackArguments','StackArgumentBytes','ProviderOwnEntries','MirInstructions','Retained','Pruned')
        machine_counts={k:summary['groupedExpectedCandidateMachine'+k] for k in machine_names}
        check(all(type(v) is int for v in machine_counts.values()) and
              tuple(machine_counts.values())==(5,8,19,22,19,0,0,3,83,5,0),machine_counts)
        physical={k:summary['groupedExpectedCandidatePhysical'+k] for k in ('Attempted','Observed','ExactImageRetained','Failure')}
        check(physical=={'Attempted':True,'Observed':True,'ExactImageRetained':True,'Failure':None},physical)
        physical_names=('GenericFunctions','GenericInstructions','GenericBytes','ControlHypotheses',
                        'ProviderFunctions','ProviderEchoes','PlacedItems','DecodedItems','ElfBytes',
                        'EntryDefinitions','TargetDefinitions','TargetCalls')
        physical_counts={k:summary['groupedExpectedCandidatePhysical'+k] for k in physical_names}
        check(all(type(v) is int for v in physical_counts.values()) and
              tuple(physical_counts.values())==(5,89,305,1024,3,3,6,6,obj.stat().st_size,5,5,8),physical_counts)
        own=read_json(ownership)
        elf=ownership_contract(own,obj,sources,summary,machine_counts,physical_counts)
        ledger.observe('expected','observed','actual closed grouped scoped admission and exact published ELF/ownership/safety')
        obs={'actualCliActions':1,'actualCompilerActions':1,'actualMetadataActions':2,'actualExternalInvocations':4,
             'targetActions':0,'actualDiagnosticCount':0,'dischargedSourceRows':len(discharged),
             'dischargedPendingRows':summary['groupedExpectedDischargedPendingRows'],
             'dischargedStageClasses':summary['groupedExpectedDischargedStageClasses'],
             'declarationCounts':counts,'providerSourceStatus':source_status,'providerSourceCounts':source_counts,
             'callerDeclarationCounts':caller_decls,'callerSourceStatus':caller_status,'callerSourceCounts':caller_counts,
             'candidate':candidate,'candidateCounts':candidate_counts,'machine':machine,'machineCounts':machine_counts,
             'physical':physical,'physicalCounts':physical_counts,'ownership':own,'decodedElf':elf,
             'compilerExit':receipt['compilerExit'],'cliExit':receipt['exitCode'],'elapsedNs':row['elapsedNs'],
             'compilerElapsedNs':receipt['compilerAction']['elapsedNs'],'safetyBytes':(out/'safety.jsonl').stat().st_size,
             'receiptBytes':(out/'receipt.json').stat().st_size,'ownershipBytes':ownership.stat().st_size,
             'objectBytes':obj.stat().st_size,'fullStrict':False,'finalAdmission':False,'scopedStrictAccepted':True}
        (ledger.directory/'grouped-final-observations.json').write_text(json.dumps(obs,indent=2)+'\n')
        print('ACTUAL_CX_STRICT_GROUPED_FINAL_ADMISSION_PASS',row['elapsedNs'],flush=True)
    except Exception as ex:
        ledger.observe('expected','observer-failed',str(ex));raise

    if a.resume_from:
        # A retained observer correction never implicitly launches fresh
        # link or target actions; explicit new grant governs missing actions.
        return
    app=ledger.directory/'expected.app';facts=ledger.directory/'link.json';linktrace=ledger.directory/'link.trace'
    linkargv=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
              '--sysroot='+str(sdk/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding',
              '-fno-exceptions','-nostdinc','-nostdinc++','-O0','-I'+str(include),
              '--linker=cxclinker','--link-facts',facts,obj,'-o',app]
    def wrap(trace,argv):
        return [tracer,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192','-e',
                'trace=execve,execveat,connect','-o',trace,*argv]
    row=ledger.run('link',wrap(linktrace,linkargv),inputs=[tracer,cxc,sdk/'sysroot',obj,ownership,out/'safety.jsonl'],
                   outputs=[linktrace,app,facts],expected_rc=0,timeout=180)
    try:
        seen_link=actual_execs(linktrace)
        check(len(seen_link)==1 and seen_link[0]['path']==str(cxc) and seen_link[0]['argv']==list(map(str,linkargv)),seen_link)
        b=app.read_bytes();check(b[:6]==bytes((127,69,76,70,2,1)) and struct.unpack_from('<HH',b,16)==(2,62),app)
        proof=read_json(facts)['proof']
        check(proof['accepted'] is True and proof['validatedInputs'] is True and proof['validatedImage'] is True and
              proof['executableBytes']==len(b),proof)
        obs.update(linkElapsedNs=row['elapsedNs'],executableBytes=len(b),actualLinkProof=proof,actualLinkActions=1)
        ledger.observe('link','observed','actual internal cxclinker using only the exact admitted combined object')
    except Exception as ex:
        ledger.observe('link','observer-failed',str(ex));raise
    targettrace=ledger.directory/'target.trace'
    row=ledger.run('target',wrap(targettrace,[app]),inputs=[tracer,app],outputs=[targettrace],expected_rc=42,timeout=60)
    try:
        seen_target=actual_execs(targettrace)
        check(len(seen_target)==1 and seen_target[0]['path']==str(app) and seen_target[0]['argv']==[str(app)],seen_target)
        obs.update(targetElapsedNs=row['elapsedNs'],targetExit=row['rc'],targetActions=1,actualExternalInvocations=6)
        ledger.observe('target','observed','actual same admitted object linked executable target42')
    except Exception as ex:
        ledger.observe('target','observer-failed',str(ex));raise
    (ledger.directory/'grouped-final-observations.json').write_text(json.dumps(obs,indent=2)+'\n')
    print('ACTUAL_CX_STRICT_GROUPED_FINAL_LINK_TARGET42_PASS',flush=True)


if __name__=='__main__':
    main()
