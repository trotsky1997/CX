#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One genuine ordered grouped Strict no-language-EH check of the private machine and physical candidate."""
import argparse
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode=True


def check(ok,message):
    if not ok:raise AssertionError(message)


def read_json(p):
    return json.loads(p.read_bytes())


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
    check(len(old_diags)==9 and (Path(first['file']),first['line'],first['column'],first['code'])==(sources[0],11,48,'CXN0001') and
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
    expected=[trace,*[out/x for x in raw_names]]
    absent=[out/'combined.obj',out/'ownership.json']
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    inputs=[tracer,cx,cxc,sdk/'sysroot',harness,*sources,provider_header,include,prior]
    if a.resume_from:
        row=ledger.retain('expected',wrapped,inputs=inputs,outputs=expected,absent=absent,expected_rc=3)
    else:
        row=ledger.run('expected',wrapped,inputs=inputs,outputs=expected,absent=absent,expected_rc=3,timeout=180)
    try:
        receipt=read_json(out/'receipt.json')
        check(receipt==read_json(d/'expected.stdout') and receipt['schema']=='cx.strict.group-task.v1' and
              receipt['operation']=='check' and receipt['groupScope']=='native-interprocedural-ownership-v1' and
              receipt['exceptionProfile']=='no-language-eh' and
              receipt['status']=='pending' and receipt['exitCode']==3 and receipt['compilerExit']==1 and
              receipt['sources']==list(map(str,sources)) and receipt['directory']==str(out) and
              receipt['fullStrict'] is False and receipt['scopedStrictAccepted'] is False and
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
              receipt['compilerAction']['exitCode']==1 and receipt['compilerAction']['launchResult']==0,receipt)
        check(receipt['sdkRoot']==receipt['selectedSdk']==str(sdk) and receipt['sysroot']==str(sdk/'sysroot'),receipt)
        check(receipt['raw']['object']==str(out/'combined.obj') and receipt['raw']['safety']==str(out/'safety.jsonl') and
              receipt['raw']['ownership']==str(out/'ownership.json') and 'ownership' not in receipt and 'formalProof' not in receipt and
              not any(x.exists() for x in absent),receipt)
        events=[json.loads(x) for x in (out/'safety.jsonl').read_text().splitlines() if x]
        policy,summary=events[0],events[-1];diags=events[1:-1]
        check(policy['kind']=='policy' and summary['kind']=='summary' and policy['cxxEdition']==23 and
              policy['schema']=='cxc.native.safety.v1' and policy['fullStrict'] is False and
              receipt['safety']=={'policy':policy,'summary':summary,'diagnostics':diags},receipt)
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
        check(summary['accepted'] is False and summary['objectBytes']==0 and
              not any(summary[k] for k in ('validatedLowIR','validatedMachine','validatedObject','validatedABI')) and
              all(x['kind']=='diagnostic' and x['unsupported'] is True and x['code']=='CXN0001' for x in diags),summary)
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
        # Prior source role pending diagnostics must remain once on the true
        # actual source unit, not frozen historical line/column guesses.
        def signature(x):
            return (x['kind'],x['code'],x['file'],x['message'],x['unsupported'])
        for prior_diag in old_diags[:8]:
            check(sum(signature(x)==signature(prior_diag) for x in diags)==1,diags)
        machine={'attempted':summary['groupedExpectedCandidateMachineAttempted'],
                 'completed':summary['groupedExpectedCandidateMachineCompleted'],
                 'failure':summary['groupedExpectedCandidateMachineFailure']}
        check(type(machine['attempted']) is bool and type(machine['completed']) is bool,machine)
        machine_names=('AbiFunctions','AbiCalls','AbiParameters','AbiReturns','RegisterArguments',
                       'StackArguments','StackArgumentBytes','ProviderOwnEntries','MirInstructions','Retained','Pruned')
        machine_counts={k:summary['groupedExpectedCandidateMachine'+k] for k in machine_names}
        check(all(type(v) is int and v>=0 for v in machine_counts.values()) and
              machine_counts['ProviderOwnEntries']<=3,machine_counts)
        if machine['completed']:
            check(machine['attempted'] is True and machine['failure'] is None and
                  machine_counts['ProviderOwnEntries']==3,machine)
            pending='grouped expected private machine selection completed; physical ELF, ABI and final admission remain unsupported'
        else:
            check(isinstance(machine['failure'],str) and bool(machine['failure']),machine)
            if not machine['attempted']:
                check(not any(machine_counts.values()),machine_counts)
                pending='grouped expected private machine gate refusal: '+machine['failure']
            else:
                pending='grouped expected private Strict backend refusal: '+machine['failure']
        def pending_row(message):
            return {'kind':'diagnostic','code':'CXN0001','file':str(sources[1]),'line':0,'column':0,
                    'message':message,'unsupported':True}
        new_pending=[x for x in diags if x['message']==pending]
        check(new_pending==[pending_row(pending)],diags)
        physical={'attempted':summary['groupedExpectedCandidatePhysicalAttempted'],
                  'observed':summary['groupedExpectedCandidatePhysicalObserved'],
                  'exactImageRetained':summary['groupedExpectedCandidatePhysicalExactImageRetained'],
                  'failure':summary['groupedExpectedCandidatePhysicalFailure']}
        check(all(type(physical[k]) is bool for k in ('attempted','observed','exactImageRetained')),physical)
        physical_names=('GenericFunctions','GenericInstructions','GenericBytes','ControlHypotheses',
                        'ProviderFunctions','ProviderEchoes','PlacedItems','DecodedItems','ElfBytes',
                        'EntryDefinitions','TargetDefinitions','TargetCalls')
        physical_counts={k:summary['groupedExpectedCandidatePhysical'+k] for k in physical_names}
        check(all(type(v) is int and v>=0 for v in physical_counts.values()),physical_counts)
        check(physical['attempted'] is machine['completed'],(machine,physical))
        physical_pending=[]
        if physical['attempted']:
            if physical['observed']:
                check(physical['exactImageRetained'] is True and physical['failure'] is None and
                      all(v>0 for v in physical_counts.values()),(physical,physical_counts))
                message='grouped expected private exact physical image observed; final admission remains unsupported'
            else:
                check(isinstance(physical['failure'],str) and bool(physical['failure']),physical)
                message='grouped expected private physical refusal: '+physical['failure']
            physical_pending=[x for x in diags if x['message']==message]
            check(physical_pending==[pending_row(message)],diags)
        else:
            check(physical=={'attempted':False,'observed':False,'exactImageRetained':False,'failure':None}
                  and not any(physical_counts.values()),(physical,physical_counts))
        check(len(diags)==8+1+len(physical_pending),diags)
        caller_diags=[x for x in diags if Path(x['file'])==sources[1]]
        first_caller=caller_diags[0]
        ledger.observe('expected','pending','actual explicit no-EH private machine/physical gate outcome, no public artifact or final admission')
        obs={'actualCliActions':1,'actualCompilerActions':1,'actualMetadataActions':2,'actualExternalInvocations':4,
             'targetActions':0,'oldFirstDiagnostics':old_diags[:3],'firstActualDiagnostic':diags[0],
             'actualDiagnosticCount':len(diags),'actualLastDiagnostic':diags[-1],'declarationCounts':counts,
             'diagnosticCollection':collection,'providerPendingRows':summary['groupedExpectedProviderSourcePendingRows'],
             'firstActualCallerDiagnostic':first_caller,'actualCallerDiagnosticCount':len(caller_diags),
             'callerDeclarationCounts':caller_decls,'callerSourceStatus':caller_status,'callerSourceCounts':caller_counts,
             'candidate':candidate,'candidateCounts':candidate_counts,'candidateFailure':summary['groupedExpectedCandidateFailure'],
             'machine':machine,'machineCounts':machine_counts,
             'physical':physical,'physicalCounts':physical_counts,'physicalPendingDiagnostic':physical_pending,
             'callerPendingRows':summary['groupedExpectedCallerSourcePendingRows'],'newPendingDiagnostic':new_pending[0],
             'exceptionProfile':receipt['exceptionProfile'],
             'firstActualConsumerLocation':next(x for x in caller_diags if Path(x['file'])==sources[1]),
             'independentRecordCounts':independent,'inertDeclarationCounts':inert,
             'groupedProviderDeclarationCounts':grouped_provider,'oldProviderCounts':old_provider,
             'providerSourceStatus':source_status,'providerSourceCounts':source_counts,
             'explicitPendingDiagnostics':[x for x in diags if 'declaration-only observation; runtime' in x['message'] or 'physical data/ABI proof remains unsupported' in x['message'] or 'whole-source role verified' in x['message']],
             'oldRuntimeCounts':runtime,'actualExecs':seen,'compilerExit':receipt['compilerExit'],'cliExit':receipt['exitCode'],
             'elapsedNs':row['elapsedNs'],'compilerElapsedNs':receipt['compilerAction']['elapsedNs'],
             'safetyBytes':(out/'safety.jsonl').stat().st_size,'receiptBytes':(out/'receipt.json').stat().st_size,
             'fullStrict':False,'finalAdmission':False}
        (ledger.directory/'grouped-candidate-physical-observations.json').write_text(json.dumps(obs,indent=2)+'\n')
        print('ACTUAL_CX_STRICT_GROUPED_CANDIDATE_PHYSICAL_FRONTIER_PASS',row['elapsedNs'],flush=True)
    except Exception as ex:
        ledger.observe('expected','observer-failed',str(ex));raise


if __name__=='__main__':
    main()
