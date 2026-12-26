#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only process provenance observer for actual full production self-bootstrap.

Consumes retained strace files from the shared attempts; never runs compiler,
linker, target, or a substitute. A declared source count is not a build count.
"""
import argparse
import ast
import json
import re
import shlex
from collections import Counter, defaultdict
from pathlib import Path

Q=r'"(?:[^"\\]|\\.)*"'
# strace -f prefixes a PID; -ff uses the trace filename PID instead.
PREFIX=re.compile(r'^(?:(?:\[pid\s+(\d+)\]|(\d+))\s+)?(?:(\d+\.\d+)\s+)?(.*)$')
START=re.compile(r'^execve\(('+Q+r'), \[((?:'+Q+r'(?:,\s*)?)*)\],')
RESUME=re.compile(r'^<\.\.\. execve resumed>')
EXIT=re.compile(r'^\+\+\+ exited with (\d+) \+\+\+$')
IP=re.compile(r'^connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b')
SOURCE_SUFFIXES={'.cpp','.cpp2','.cc','.cxx','.c','.cppm','.ixx'}


def read_paths(prefixes):
    seen=set()
    for p in prefixes:
        if p.is_file():
            paths=[p]
        else:
            paths=sorted(p.parent.glob(p.name+'.*'))
            assert paths,('missing actual trace prefix',str(p))
        for path in paths:
            actual=path.resolve(strict=True)
            assert actual not in seen,('duplicate receipt',actual)
            seen.add(actual)
            yield actual


def observe(paths):
    events=[]; calls=Counter(); total=0
    for trace in paths:
        total+=trace.stat().st_size
        pending={}; latest={}; file_pid=trace.suffix[1:]
        if not file_pid.isdecimal(): file_pid='single'
        for line in trace.read_text(errors='replace').splitlines():
            m=PREFIX.match(line)
            assert m
            pid=m[1] or m[2] or file_pid
            body=m[4]
            if IP.match(body):
                calls['ipConnects']+=1
            for name in ('execve','connect','openat','read','newfstatat','statx',
                         'readlink','getdents64','mmap','munmap','brk'):
                if body.startswith(name+'('):
                    calls[name]+=1
            if body.startswith('execve('):
                sm=START.match(body)
                if sm is None:
                    # A failed PATH probe can be truncated; never ignore a successful exec.
                    assert not re.search(r'=\s+0$',body) and '<unfinished ...>' not in body,('unparsed exec',trace,line)
                    continue
                row={'pid':pid,'trace':str(trace),'exe':ast.literal_eval(sm[1]),
                     'argv':[ast.literal_eval(x) for x in re.findall(Q,sm[2])]}
                if '<unfinished ...>' in body:
                    pending[pid]=row
                elif re.search(r'=\s+0$',body):
                    events.append(row); latest[pid]=row
            elif RESUME.match(body):
                row=pending.pop(pid,None)
                assert row is not None,('missing actual exec prefix',trace,line)
                if re.search(r'=\s+0$',body):
                    events.append(row); latest[pid]=row
            elif (end:=EXIT.match(body)) and pid in latest:
                latest[pid]['exit']=int(end[1])
            elif body.startswith('+++ killed by ') and pid in latest:
                latest[pid]['signal']=body
        assert not pending,('unfinished actual exec',trace,pending)
    assert events, 'no successful process evidence'
    return events,calls,total


def path_option(argv,flag):
    for i,a in enumerate(argv):
        if a==flag and i+1<len(argv): return argv[i+1]
        if a.startswith(flag+'='): return a[len(flag)+1:]
    return None


def kind_of(event,seeds,generation1,roots,metadata):
    argv=event['argv']; exe=Path(event['exe']).resolve()
    assert argv,('no actual argv',event)
    if exe in seeds or exe in generation1:
        product=seeds.get(exe,generation1.get(exe))
        event['generationInput']=1 if exe in generation1 else 0
        event['product']=product
        if product=='cxc':
            if '-c' in argv:
                assert '--strict' in argv and '--backend=native' in argv and '--compile-device=cpu' in argv,('not Native Strict',event)
                event['kind']='nativeCompile'
                actual_sources=[]
                for a in argv[1:]:
                    if not a.startswith('-') and Path(a).suffix in SOURCE_SUFFIXES:
                        source=Path(a)
                        assert source.is_absolute(),('require actual absolute source',event)
                        resolved=source.resolve(strict=True)
                        assert any(resolved.is_relative_to(r) for r in roots),('not a production task source',resolved)
                        actual_sources.append(str(resolved))
                assert actual_sources,('not an observed production source compile',event)
                event['sources']=actual_sources
                output=path_option(argv,'-o')
                assert output and Path(output).is_absolute(),('no actual object path',event)
                event['output']=output
            elif '--linker=cxclinker' in argv or path_option(argv,'--linker')=='cxclinker':
                assert '--backend=native' in argv,('not Native linker',event)
                event['kind']='nativeLink'
                event['output']=path_option(argv,'-o')
            else:
                assert any(x in argv for x in ('--version','--help','sdk','version','--plan','--target-help','--targets')),('unknown compiler action',event)
                event['kind']='compilerMetadata'
        else:
            assert any(x in argv for x in ('build','project','--version','--help')),('unknown CX action',event)
            event['kind']='cxInvocation'
    elif exe in metadata:
        event['kind']='declaredMetadataProcess'
        # Exact executable identities plus bounded metadata-only command shape.
        # The only Make target is the actual production source-list query;
        # the optional shell can only execute its printf source-list recipe.
        if exe.name=='make':
            assert argv[1:]==['--no-print-directory','-f','-','s40-native-sources'],event
        elif exe.name in ('sh','bash','dash'):
            assert len(argv)==3 and argv[1]=='-c',event
            command=argv[2]
            assert not any(op in command for op in (';','|','&','$',chr(96),'<','>')),event
            words=shlex.split(command)
            assert len(words)>2 and words[0]=='printf' and words[1]==r'%s\n',event
            assert all(re.fullmatch(r'[A-Za-z_0-9./-]+',x) for x in words[2:]),event
        else:
            scripts=[Path(a) for a in argv[1:] if a.endswith('.py') and Path(a).is_absolute()]
            assert any(any(script.resolve().is_relative_to(r) for r in roots) and
                       script.name in ('native_self_bootstrap.py','s40_native_cx_bootstrap_attempt.py',
                                       's40_native_self_bootstrap_gate.py') for script in scripts),event
        # A metadata process is never counted as Native compiler or generation.
    else:
        raise AssertionError(('unapproved successful process',event))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx',type=Path,required=True)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cx-root',type=Path,required=True)
    p.add_argument('--cxc-root',type=Path,required=True)
    p.add_argument('--trace',type=Path,action='append',required=True,
                   help='actual saved trace file, or exact -ff trace prefix; repeat')
    p.add_argument('--metadata-process',type=Path,action='append',default=[],
                   help='exact permitted producer metadata process; never compile/link credit')
    p.add_argument('--generation1-cx',type=Path)
    p.add_argument('--generation1-cxc',type=Path)
    p.add_argument('--expect-blocked',action='store_true')
    args=p.parse_args()
    seeds={args.cx.resolve(strict=True):'cx',args.cxc.resolve(strict=True):'cxc'}
    roots=[args.cx_root.resolve(strict=True),args.cxc_root.resolve(strict=True)]
    generation1={}
    for path,product in ((args.generation1_cx,'cx'),(args.generation1_cxc,'cxc')):
        if path:
            resolved=path.resolve(strict=True)
            assert resolved not in seeds and resolved not in generation1
            generation1[resolved]=product
    metadata=set()
    for path in args.metadata_process:
        actual=path.resolve(strict=True)
        assert actual.name in ('make','sh','bash','dash') or actual.name.startswith('python'),('not a declared metadata tool',actual)
        assert actual not in seeds and actual not in generation1
        metadata.add(actual)
    events,calls,extent=observe(read_paths(args.trace))
    counts=Counter(); sources=defaultdict(set); failures=[]; accepted=[]
    for event in events:
        kind_of(event,seeds,generation1,roots,metadata)
        counts[event['kind']]+=1
        if event['kind']=='nativeCompile':
            assert 'exit' in event or 'signal' in event,('no actual compiler exit',event)
            key='generation'+str(event['generationInput']+1)
            sources[key].update(event['sources'])
            (accepted if event.get('exit')==0 else failures).append(event)
            if event.get('exit')!=0:
                # The production runner uses fresh attempt objects; evidence of
                # a failed object appearing is not a successful publication.
                event['outputPresentAtObservation']=Path(event['output']).exists()
    assert calls['ipConnects']==0,('actual IP network activity',calls)
    if args.expect_blocked:
        assert failures, 'blocked trace needs an actual failed source compilation'
        assert not accepted and not generation1 and counts['nativeLink']==0
        assert all(not event['outputPresentAtObservation'] for event in failures)
    report={'scope':'native-production-process-observation-v1',
            'status':'blocked' if args.expect_blocked else 'observed-not-certified',
            'observedProcessCounts':dict(counts),'traceBytes':extent,
            'observedTraceSyscalls':dict(calls),'attemptedSourcePaths':{k:sorted(v) for k,v in sources.items()},
            'acceptedCompileCount':len(accepted),'failedCompileCount':len(failures),
            'observedGeneration1CompilerExecutions':sum(e.get('generationInput')==1 and e.get('product')=='cxc' for e in events),
            'nativeLinkAttempts':counts['nativeLink'],
            'certification':'none; process evidence is not complete generation certification',
            'events':events}
    print(json.dumps(report,indent=2,sort_keys=True))

if __name__=='__main__':
    main()
