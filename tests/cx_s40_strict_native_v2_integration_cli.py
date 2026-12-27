#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native cx strict v2 changed source tasks and read-only receipt queries."""
import argparse
import json
import os
import re
import sys
from pathlib import Path

sys.dont_write_bytecode=True
from cx_s40_formal_native_integration_cli import (
    OBLIGATIONS, actual_execs, check, compile_contract, observe_program,
    read_json, read_safety, strict_result,
)

EDGES=((),(0,),(1,),(2,),(1,3),(0,2,3,4),(5,),(0,4),(2,3,5,6),(4,5,6,7,8))
REQUIREMENTS=(
    ('ordered-unit-provenance','source-semantic-identity','normal-handoff','projected-call-effects'),
    ('program-symbol-signature','preopt-use-def','caller-region-identity','direct-call-constants'),
    ('selected-mir-call-identity','target-register-stack-plan'),
    ('placed-machine-range','physical-relocation-identity','independent-machine-decoder'),
    ('preopt-scalar-control-cfg','placed-scalar-control','exhaustive-normal-path-traces'),
    ('placed-machine-range','physical-relocation-identity','independent-machine-decoder','provider-store-return-identity','provider-destructor-closure'),
    ('source-layout-query-identity','typed-readonly-data-identity','actual-elf-roundtrip'),
    ('exception-cfg-cleanup','initialization-ownership-lifetime'),
    ('target-register-stack-plan','actual-elf-roundtrip','target-abi-return-call-boundary'),
    ('actual-strict-gate',),
)
REVISIONS=(
    ('ordered-source-closure','compiler-sdk-options-target','semantic-graph','program-lowir','cfg-ssa-region'),
    ('compiler-sdk-options-target','program-lowir','cfg-ssa-region'),
    ('compiler-sdk-options-target','program-lowir','mir-selection'),
    ('compiler-sdk-options-target','mir-selection','placed-object'),
    ('program-lowir','cfg-ssa-region','mir-selection','placed-object'),
    ('semantic-graph','program-lowir','mir-selection','placed-object'),
    ('ordered-source-closure','semantic-graph','program-lowir','placed-object','elf-serialization'),
    ('semantic-graph','program-lowir','cfg-ssa-region','exception-lifetime','strict-policy'),
    ('compiler-sdk-options-target','mir-selection','placed-object','elf-serialization'),
    ('compiler-sdk-options-target','strict-policy'),
)
READ_ONLY_TRACE=(
    'execve,execveat,clone,clone3,fork,vfork,connect,open,openat,openat2,creat,'
    'write,writev,pwrite64,pwritev,pwritev2,truncate,ftruncate,rename,renameat,renameat2,'
    'unlink,unlinkat,mkdir,mkdirat,rmdir,link,linkat,symlink,symlinkat,chmod,fchmod,'
    'fchmodat,chown,fchown,fchownat,lchown,utime,utimes,utimensat,mmap,msync'
)
MUTATIONS=set(READ_ONLY_TRACE.split(','))-{
    'execve','execveat','connect','open','openat','openat2','write','writev','mmap'
}


def graph_contract(graph):
    check(graph['schema']=='cxc.native-formal-rule-graph.v2' and
          graph['scope']=='native.expected.normal-caller.v1' and graph['registryRevision']==1,graph)
    rules=graph['rules']
    check(tuple(x['id'] for x in rules)==OBLIGATIONS,rules)
    for i,row in enumerate(rules):
        check(set(row)=={'id','implementation','prerequisites','requirements','invalidatedBy','diagnostics'},row)
        check(row['implementation']==('active' if i<5 else 'pending'),row)
        check(row['prerequisites']==[OBLIGATIONS[n] for n in EDGES[i]],row)
        check(row['requirements']==list(REQUIREMENTS[i]) and row['invalidatedBy']==list(REVISIONS[i]),row)
        check(row['diagnostics']==(['CXN0001','CXN1003'] if i in (7,9) else ['CXN0001']),row)
    check(graph['diagnosticCategories']==[
        {'code':'CXN0001','category':'unsupported','meaning':'required proof unavailable or outside checked scope'},
        {'code':'CXN1003','category':'possibly-uninitialized-read','meaning':'possibly uninitialized scalar read'},
    ],graph)
    return graph


def file_state(path):
    s=path.stat()
    return (s.st_dev,s.st_ino,s.st_size,s.st_mtime_ns,s.st_ctime_ns,path.read_bytes())


def snapshot(paths):
    files=set()
    for p in paths:
        if p.is_dir():
            files.update(x for x in p.rglob('*') if x.is_file())
        else:
            check(p.is_file(),p);files.add(p)
    return {str(p):file_state(p) for p in files}


def read_only_trace(trace, cx, argv, receipt_paths):
    rows=actual_execs(trace)
    check(len(rows)==1 and rows[0]['path']==str(cx) and rows[0]['syscall']=='execve'
          and rows[0]['argv']==list(map(str,argv)),rows)
    raw=trace.read_text(errors='strict')
    for line in raw.splitlines():
        m=re.match(r'^\s*\d+\s+\d+\.\d+\s+([a-zA-Z0-9_]+)\((.*)',line)
        if not m:continue
        name,arg=m.groups()
        check(name not in MUTATIONS,(name,line))
        if name in ('open','openat','openat2'):
            check(not re.search(r'\bO_(?:WRONLY|RDWR|CREAT|TRUNC|APPEND|TMPFILE)\b',arg),line)
        if name in ('write','writev'):
            check(re.match(r'^[12](?:<[^>]+>)?,',arg),line)
        if name=='mmap':
            check(not ('MAP_SHARED' in arg and 'PROT_WRITE' in arg),line)
    for receipt in receipt_paths:
        check(str(receipt) in raw,receipt)
        try:r=read_json(receipt)
        except (ValueError,TypeError):continue
        if not isinstance(r,dict):continue
        recorded=[*r.get('sources',[]),*r.get('raw',{}).values()]
        for line in raw.splitlines():
            if re.search(r'\bopen(?:at2?)?\(',line):
                check(not any(isinstance(x,str) and x and ('"'+x+'"') in line for x in recorded),
                      ('historical query opened embedded source/sidecar',line))
    return rows


def run_compile(ledger, trace_tool, cx, cxc, sdk, sources, includes, operation, label, rc, status,
                harness, provider_header, json_mode, origin=None):
    d=origin if origin is not None else ledger.directory
    out=d/(label+'-task');trace=d/(label+'.trace')
    argv=[cx,'strict',operation,*sources,'--cxc',cxc,'--out',out]
    for include in includes:argv.extend(['--include',include])
    if json_mode:argv.append('--json')
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192',
             '-e','trace=execve,execveat,connect','-o',trace,*argv]
    outputs=[trace]+[out/x for x in ('receipt.json','version.stdout','version.stderr','sdk.stdout','sdk.stderr','compiler.stdout','compiler.stderr')]
    absent=[]
    if operation=='observe':
        outputs += [out/'program.json',out/'program.o']
    elif label=='check-safe':
        outputs += [out/x for x in ('source.obj','safety.jsonl','typed.json','dependencies.json','diagnostics.json')]
    else:
        outputs += [out/'safety.jsonl',out/'diagnostics.json'];absent += [out/'source.obj']
    inputs=[trace_tool,cx,cxc,sdk/'sysroot',harness,*sources]
    if operation=='observe':inputs += [provider_header,*includes]
    if origin is not None:
        outer=ledger.retain(label,wrapped,inputs=inputs,outputs=outputs,absent=absent,expected_rc=rc)
    else:
        outer=ledger.run(label,wrapped,inputs=inputs,outputs=outputs,absent=absent,expected_rc=rc,timeout=180)
    try:
        seen=actual_execs(trace)
        check(len(seen)==4 and seen[0]['path']==str(cx) and seen[0]['argv']==list(map(str,argv)),seen)
        check(all(x['path']==str(cxc) and x['syscall']=='execveat' and x['fd']>=3 and
                  x['environment']==['LC_ALL=C','NO_COLOR=1'] for x in seen[1:]),seen)
        receipt=read_json(out/'receipt.json')
        check(receipt['schema']=='cx.strict.task.v2' and receipt['operation']==operation and receipt['status']==status
              and receipt['exitCode']==rc and receipt['compilerActions']==1 and receipt['discoveryActions']==2
              and receipt['sources']==list(map(str,sources)) and Path(receipt['directory'])==out and
              receipt['fullStrict'] is False and receipt['finalAdmission'] is False and
              receipt['scopedStrictAccepted']==(label=='check-safe'),receipt)
        if json_mode:check(read_json(d/(label+'.stdout'))==receipt,receipt)
        compiler_argv=receipt['argv']
        obj=compile_contract(compiler_argv,cxc,sdk,out,operation,sources,includes)
        probes=receipt['discovery']
        expected=[[str(cxc),'--backend=native','--version','--json'],
                  [str(cxc),'sdk','inspect','--root',str(sdk),'--target','linux-x64','--json','--component','freestanding-runtime']]
        check([x['role'] for x in probes]==['version','sdk'] and
              [x['argv'] for x in probes]==expected and all(x['exitCode']==0 and x['launchResult']==0 for x in probes),probes)
        check([x['argv'] for x in seen[1:]]==expected+[compiler_argv],seen)
        action=receipt['compilerAction']
        check(action['role']=='compiler' and action['argv']==compiler_argv and action['exitCode']==receipt['compilerExit']
              and action['launchResult']==0,action)
        check(receipt['sdkRoot']==str(sdk) and receipt['selectedSdk']==str(sdk) and receipt['sysroot']==str(sdk/'sysroot'),receipt)
        check(Path(receipt['raw']['object'])==obj,receipt)
        actual_version=read_json(out/'version.stdout');actual_sdk=read_json(out/'sdk.stdout')
        check(actual_version['schema']=='cxc.driver.v1' and actual_version['backend']=='native'
              and actual_version['frontend']=='CXCfronted' and actual_version['gnuDriver'] is None and
              actual_version['available'] is True and actual_sdk['accepted'] is True and
              actual_sdk['driverIdentity']=='same-file' and actual_sdk['driver']==str(cxc),actual_sdk)
        if operation=='observe':
            check(receipt['compilerExit']==0 and receipt['programComplete'] is False,receipt)
            detail=observe_program(out,sources,label=='observe-positive')
            proof=read_json(out/'program.json')['formalProof']
            check(receipt['formalProof']==proof,receipt)
            detail['ruleGraph']=graph_contract(proof['ruleGraph'])
        else:
            check((receipt['compilerExit']==0)==(label=='check-safe'),receipt)
            detail=strict_result(label.replace('check-','strict-'),out,sources[0])
            events,policy,summary=read_safety(out)
            check(receipt['safety']=={'policy':policy,'summary':summary,'diagnostics':[x for x in events if x.get('kind')=='diagnostic']},receipt)
        ledger.observe(label,'observed' if rc==0 else 'pending' if rc==3 else 'expected-refusal',
                       'actual v2 source route, raw compiler evidence and exact process provenance checked')
        print(label,status,rc,outer['elapsedNs'],flush=True)
        return {'status':status,'receipt':str(out/'receipt.json'),'actualExecs':seen,
                'compileActions':1,'discoveryActions':2,'rawObservation':detail}
    except Exception as ex:
        ledger.observe(label,'observer-failed',str(ex));raise


def query(ledger, trace_tool, cx, label, arguments, rc, receipt_paths, preserve, validator, origin=None):
    d=origin if origin is not None else ledger.directory;trace=d/(label+'.trace');argv=[cx,*arguments]
    before=snapshot(preserve)
    wrapped=[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-v','-s','8192','-e',
             'trace='+READ_ONLY_TRACE,'-o',trace,*argv]
    if origin is not None:
        outer=ledger.retain(label,wrapped,inputs=[trace_tool,cx,*receipt_paths],outputs=[trace],absent=[],expected_rc=rc)
    else:
        outer=ledger.run(label,wrapped,inputs=[trace_tool,cx,*receipt_paths],outputs=[trace],
                         absent=[],expected_rc=rc,timeout=60)
    try:
        rows=read_only_trace(trace,cx,argv,receipt_paths)
        check(before==snapshot(preserve),'read-only query modified a retained receipt or artifact')
        detail=validator(d/(label+'.stdout'))
        ledger.observe(label,'pending' if rc==3 else 'expected-refusal','actual read-only task/query; zero CXC, probes, targets or file mutations')
        print(label,rc,outer['elapsedNs'],flush=True)
        return {'status':'historical' if rc==3 else 'invalid','actualExecs':rows,
                'compileActions':0,'discoveryActions':0,'observation':detail}
    except Exception as ex:
        ledger.observe(label,'observer-failed',str(ex));raise


def view_contract(path, operation, status, rc):
    v=read_json(path)
    check(v['schema']=='cx.strict.view.v2' and v['view']==operation and v['status']==status
          and v['exitCode']==rc and v['historical'] is True and v['currentProof'] is False
          and v['fullStrict'] is False and v['finalAdmission'] is False and
          v['compilerActions']==v['discoveryActions']==v['targetActions']==0 and v['nextRequested'] is False,v)
    return v


def projection_contract(projection, receipt_path):
    r=read_json(receipt_path)
    for key in ('schema','operation','status','exitCode','compiler','directory','sources','argv','raw','diagnostics'):
        check(projection[key]==r[key],(key,projection))
    check(projection['path']==str(receipt_path) and projection['scopedStrictAcceptedHistorical']==r['scopedStrictAccepted']
          and projection['recordedCompilerActions']==r['compilerActions'] and
          projection['recordedDiscoveryActions']==r['discoveryActions'] and
          projection['formalProof']==r.get('formalProof') and projection['programComplete']==r.get('programComplete'),projection)
    return r


def inspect_json(path, receipt, frontier_status, ready):
    v=view_contract(path,'inspect','historical',3)
    r=projection_contract(v['receipt'],receipt)
    proof=r.get('formalProof') or {}
    check(v['graphAvailable']==('ruleGraph' in proof),v)
    f=v['frontier']
    check(f['status']==frontier_status and f['ready']==ready and not f['refused'],f)
    if proof:
        candidate=next((x for x in proof['obligations'] if x['state']!='observed'),None)
        check(f['recordedCandidate']==candidate,f)
        if frontier_status=='ready':
            expected=[]
            for i in range(5,10):
                blocked=[OBLIGATIONS[x] for x in EDGES[i] if proof['obligations'][x]['state']!='observed']
                if blocked:expected.append({'id':OBLIGATIONS[i],'blockedBy':blocked})
            check(f['blocked']==expected,f)
        else:check(not f['blocked'],f)
    return v


def inspect_next(path, receipt, state, ready):
    raw=path.read_text()
    for line in ('strict inspect: historical evidence (not a current check)','view status: historical (exit 3)',
                 'historical=true','currentProof=false','fullStrict=false','finalAdmission=false',
                 'compilerActions=0','discoveryActions=0','targetActions=0',
                 'receipt: '+str(receipt),'frontier: '+state):
        check(line in raw.splitlines(),(line,raw))
    check([x.removeprefix('ready pending: ') for x in raw.splitlines() if x.startswith('ready pending: ')]==ready,raw)
    recorded=next(x for x in read_json(receipt)['formalProof']['obligations'] if x['state']!='observed')
    rows=[x.removeprefix('recorded candidate: ') for x in raw.splitlines() if x.startswith('recorded candidate: ')]
    check(len(rows)==1 and json.loads(rows[0])==recorded,raw)
    return {'frontier':state,'ready':ready,'recordedCandidate':recorded}


def rules_json(path, receipt):
    v=view_contract(path,'rules','historical',3)
    r=projection_contract(v['receipt'],receipt)
    expected=(r.get('formalProof') or {}).get('ruleGraph')
    check(v['graphAvailable']==(expected is not None) and v['ruleGraph']==expected,v)
    if expected is not None:graph_contract(v['ruleGraph'])
    return v


def compare_json(path, previous, current, comparable):
    v=view_contract(path,'compare','historical' if comparable else 'incomparable',3 if comparable else 2)
    a=projection_contract(v['previous'],previous);b=projection_contract(v['current'],current)
    check(v['comparable'] is comparable and isinstance(v['comparisonReason'],str) and
          (v['comparisonReason']=='' if comparable else bool(v['comparisonReason'])),v)
    if comparable:
        old=a['formalProof']['obligations'];new=b['formalProof']['obligations']
        expected=[{'id':x['id'],'previousState':x['state'],'currentState':y['state'],
                   'previousReason':x['reason'],'currentReason':y['reason'],
                   'changed':(x['state'],x['reason'])!=(y['state'],y['reason'])} for x,y in zip(old,new)]
        check(v['transitions']==expected,v)
    else:check(v['transitions']==[],v)
    return v


def invalid_json(path):
    v=view_contract(path,'inspect','invalid',2)
    check(isinstance(v['reason'],str) and v['reason'] and 'receipt' not in v,v)
    return v


def alias_refused(path):
    raw=path.read_text()+path.with_suffix('.stderr').read_text()
    check('strict: invalid (exit 2)' in raw.splitlines() and 'reason: expected cx strict with bounded arguments' in raw.splitlines() and 'cx.strict.task.v2' not in raw and 'cx.strict.view.v2' not in raw,raw)
    return {'oldAliasRejected':True}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx',type=Path,required=True);p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-source',type=Path,required=True);p.add_argument('--cx-source',type=Path,required=True)
    p.add_argument('--v1-receipts',type=Path,required=True);p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--resume-from',type=Path,help='retain the exact accepted first 14 actions; execute nine missing only')
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cxc_source=a.cxc_source.resolve(strict=True);cx_source=a.cx_source.resolve(strict=True)
    v1=a.v1_receipts.resolve(strict=True)
    v1positive=(v1/'observe-positive-task/receipt.json').resolve(strict=True)
    v1safe=(v1/'strict-safe-task/receipt.json').resolve(strict=True)
    old_ledger=read_json(v1/'formal-integration-observations.json')
    check(old_ledger['totals']=={'actualCliActions':8,'actualCompilerActions':7,'actualMetadataActions':14,'actualExternalInvocations':29},old_ledger)
    check(read_json(v1positive)['schema']=='cx.formal.task.v1' and read_json(v1safe)['scopedStrictAccepted'] is True,v1)
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    origin=a.resume_from.resolve(strict=True) if a.resume_from else None
    ledger=ActionLedger(a.receipts,resume_from=origin);d=ledger.directory
    task_root=origin if origin is not None else d
    if origin is not None:
        prior=read_json(origin/'formal-actions.json')['actions']
        check(len(prior)==14 and list(prior)[-1]=='compare-v2-self' and
              prior['compare-v2-self']['rc']==3 and prior['compare-v2-self']['status']=='observer-failed',prior)
    trace_tool=Path('/usr/bin/strace').resolve(strict=True)
    samples=cxc_source/'dev/tests/fixtures';observe=samples/'native_expected_return';strict=samples/'native_strict_scope'
    provider=(observe/'provider.cpp').resolve(strict=True);provider_header=(observe/'provider.hpp').resolve(strict=True)
    includes=[(cx_source/'src/runtime').resolve(strict=True)]
    cases=[
        ('observe-positive','observe',[provider,observe/'consumer.cpp'],3,'pending',False),
        ('observe-unguarded','observe',[provider,observe/'unguarded-caller.cpp'],3,'pending',True),
        ('check-safe','check',[strict/'safe-addition.cpp'],0,'verified-scoped',False),
        ('check-refused','check',[strict/'cfg-zero-uninit.cpp'],1,'refused',False),
        ('check-pending','check',[strict/'abi-unknown-extern.cpp'],3,'pending',True),
    ]
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    results={}
    def save():
        (d/'strict-v2-integration-observations.json').write_text(json.dumps({'actions':results},indent=2)+'\n')
    for label,operation,sources,rc,status,json_mode in cases:
        results[label]=run_compile(ledger,trace_tool,cx,cxc,sdk,[x.resolve(strict=True) for x in sources],
                                    includes if operation=='observe' else [],operation,label,rc,status,harness,
                                    provider_header,json_mode,origin)
        save()
    positive=task_root/'observe-positive-task/receipt.json';unguarded=task_root/'observe-unguarded-task/receipt.json'
    check(results['observe-positive']['rawObservation']['ruleGraph']==results['observe-unguarded']['rawObservation']['ruleGraph'],
          'producer registry must be the same actual catalog for applicable and no-plan tasks')
    # Exact historical file copy is valid only as history. Negative controls
    # deliberately damage copies; none is an actual new compiler transaction.
    mutations=task_root/'mutation-controls'
    if origin is None:mutations.mkdir()
    else:check(mutations.is_dir(),mutations)
    def control(path,data):
        if origin is None:path.write_bytes(data)
        else:check(path.read_bytes()==data,('retained mutation control differs',path))
    copy=mutations/'historical-v1-byte-copy.json';control(copy,v1positive.read_bytes())
    wrong_path=mutations/'invalid-recorded-path.json';r=read_json(v1positive)
    r['raw']['object']=str(v1safe.parent/'source.obj')
    control(wrong_path,json.dumps(r).encode())
    wrong_provenance=mutations/'invalid-action-provenance.json';r=read_json(v1positive)
    r['compilerAction']['argv']=r['compilerAction']['argv']+['--strict']
    control(wrong_provenance,json.dumps(r).encode())
    malformed=mutations/'invalid-truncated-json.json';control(malformed,v1positive.read_bytes()[:-9])
    # Comparator-only structural mutation: no actual compiler ran with this
    # additional include. It cannot be evidence or establish current proof.
    changed_flags=mutations/'comparison-only-altered-include.json';r=read_json(positive)
    first_role=r['argv'].index('-flto=full')
    extra_include='-I'+str(cx_source/'src')
    check(extra_include not in r['argv'],r['argv'])
    r['argv'].insert(first_role,extra_include);r['compilerAction']['argv']=list(r['argv'])
    control(changed_flags,json.dumps(r).encode())
    preserve=[v1,*[task_root/(x[0]+'-task') for x in cases],mutations]
    views=[
        ('inspect-v1',['strict','inspect',v1positive,'--json'],3,[v1positive],lambda p:inspect_json(p,v1positive,'graph-unavailable',[])),
        ('inspect-v1-next',['strict','inspect',v1positive,'--next'],3,[v1positive],lambda p:inspect_next(p,v1positive,'graph-unavailable',[])),
        ('inspect-v1-safe',['strict','inspect',v1safe,'--json'],3,[v1safe],lambda p:inspect_json(p,v1safe,'graph-unavailable',[])),
        ('rules-v1',['strict','rules',v1positive,'--json'],3,[v1positive],lambda p:rules_json(p,v1positive)),
        ('inspect-v2',['strict','inspect',positive,'--json'],3,[positive],lambda p:inspect_json(p,positive,'ready',[OBLIGATIONS[5],OBLIGATIONS[7]])),
        ('inspect-v2-next',['strict','inspect',positive,'--next'],3,[positive],lambda p:inspect_next(p,positive,'ready',[OBLIGATIONS[5],OBLIGATIONS[7]])),
        ('inspect-v2-no-plan',['strict','inspect',unguarded,'--json'],3,[unguarded],lambda p:inspect_json(p,unguarded,'scope-not-selected',[])),
        ('rules-v2',['strict','rules',positive,'--json'],3,[positive],lambda p:rules_json(p,positive)),
        ('compare-v2-self',['strict','compare',positive,positive,'--json'],3,[positive],lambda p:compare_json(p,positive,positive,True)),
        ('compare-v2-sources',['strict','compare',positive,unguarded,'--json'],2,[positive,unguarded],lambda p:compare_json(p,positive,unguarded,False)),
        ('compare-v1-v2',['strict','compare',v1positive,positive,'--json'],2,[v1positive,positive],lambda p:compare_json(p,v1positive,positive,False)),
        ('compare-v2-scope',['strict','compare',positive,task_root/'check-safe-task/receipt.json','--json'],2,[positive,task_root/'check-safe-task/receipt.json'],lambda p:compare_json(p,positive,task_root/'check-safe-task/receipt.json',False)),
        ('compare-mutated-flags',['strict','compare',positive,changed_flags,'--json'],2,[positive,changed_flags],lambda p:compare_json(p,positive,changed_flags,False)),
        ('inspect-v1-copy',['strict','inspect',copy,'--json'],3,[copy],lambda p:inspect_json(p,copy,'graph-unavailable',[])),
        ('inspect-invalid-json',['strict','inspect',malformed,'--json'],2,[malformed],invalid_json),
        ('inspect-invalid-path',['strict','inspect',wrong_path,'--json'],2,[wrong_path],invalid_json),
        ('inspect-invalid-provenance',['strict','inspect',wrong_provenance,'--json'],2,[wrong_provenance],invalid_json),
        ('old-formal-alias',['formal','--help','--json'],2,[],alias_refused),
    ]
    if origin is not None:
        check(list(prior)==[x[0] for x in cases]+[x[0] for x in views[:9]],list(prior))
    for label,args,rc,paths,validator in views:
        retained=origin if origin is not None and label in prior else None
        results[label]=query(ledger,trace_tool,cx,label,args,rc,paths,preserve,validator,retained);save()
    totals={'actualCliActions':len(results),'actualCompilerActions':sum(x['compileActions'] for x in results.values()),
            'actualMetadataActions':sum(x['discoveryActions'] for x in results.values()),
            'actualExternalInvocations':sum(len(x['actualExecs']) for x in results.values()),
            'readOnlyQueries':len(views),'targetActions':0}
    check(totals=={'actualCliActions':23,'actualCompilerActions':5,'actualMetadataActions':10,
                   'actualExternalInvocations':38,'readOnlyQueries':18,'targetActions':0},totals)
    (d/'strict-v2-integration-observations.json').write_text(json.dumps({'actions':results,'totals':totals},indent=2)+'\n')
    print('ACTUAL_CX_STRICT_V2_SOURCE_TASK_AND_HISTORICAL_QUERY_DOGFOOD_PASS',flush=True)


if __name__=='__main__':
    main()
