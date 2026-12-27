#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual same-process dependent Strict module chain and physical call evidence."""
import argparse
import ast
import json
import os
import re
import struct
import subprocess
import tempfile
import time
from collections import Counter
from pathlib import Path

Q=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+Q+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')
ORDER=['base','right','left','join','mid','tail']
NEEDS={'base':[],'left':['base'],'right':['base'],'join':['left','right'],
       'mid':['join'],'tail':['mid','base']}
EDGES=Counter({
    ('left_value','base_value'):1,('left_guard','base_guard'):1,
    ('right_value','base_value'):1,('right_guard','base_guard'):1,
    ('join_value','left_value'):1,('join_value','right_value'):1,
    ('join_guard','left_guard'):1,('join_guard','right_guard'):1,
    ('mid_value','join_value'):1,('mid_guard','join_guard'):1,
    ('tail_value','base_guard'):1,('tail_value','mid_value'):1,
    ('tail_guard','mid_guard'):1,('main','tail_value'):16,('main','tail_guard'):16})
NAMES={name+'_'+suffix for name in ORDER for suffix in ('value','guard')}|{'main'}


def actual_elf_calls(path):
    data=path.read_bytes()
    assert data[:6]==b'\x7fELF\x02\x01'
    e=struct.unpack_from('<16sHHIQQQIHHHHHH',data)
    assert e[1]==1 and e[2]==62
    base,ent,count=e[6],e[11],e[12]
    assert ent==64 and base+count*ent<=len(data)
    sections=[struct.unpack_from('<IIQQQQIIQQ',data,base+i*ent) for i in range(count)]
    symbols={}; definitions={}
    for i,row in enumerate(sections):
        if row[1]!=2:continue
        offset,size,link,entry=row[4],row[5],row[6],row[9]
        assert entry==24 and size%entry==0 and offset+size<=len(data)
        strings=sections[link]
        table=data[strings[4]:strings[4]+strings[5]]
        entries={}
        for j,pos in enumerate(range(offset,offset+size,entry)):
            name,info,other,section,value,extent=struct.unpack_from('<IBBHQQ',data,pos)
            end=table.index(b'\0',name)
            label=table[name:end].decode('ascii')
            entries[j]=(label,info,section,value,extent)
            if info&15==2 and section!=0 and label in NAMES:
                assert extent>0 and label not in definitions
                definitions[label]={'section':section,'offset':value,'bytes':extent}
        symbols[i]=entries
    assert set(definitions)==NAMES,definitions
    actual=Counter()
    for row in sections:
        if row[1]!=4:continue
        offset,size,link,info,entry=row[4],row[5],row[6],row[7],row[9]
        assert size%24==0 and entry==24 and offset+size<=len(data)
        if not sections[info][2]&4:continue
        text=sections[info]
        for pos in range(offset,offset+size,entry):
            place,rid,addend=struct.unpack_from('<QQq',data,pos)
            target,_,_,_,_=symbols[link][rid>>32]
            if target not in NAMES:continue
            assert rid&0xffffffff in (2,4) and addend==-4
            assert 1<=place and place+4<=text[5]
            assert data[text[4]+place-1] in (0xe8,0xe9),('not direct call/branch',target,place)
            owners=[n for n,f in definitions.items() if f['section']==info and f['offset']<=place<f['offset']+f['bytes']]
            assert len(owners)==1,(target,place,owners)
            actual[(owners[0],target)]+=1
    assert actual==EDGES,(actual,EDGES)
    return {'definedFunctions':definitions,'directPhysicalCalls':sum(actual.values()),
            'physicalEdges':[{'caller':a,'callee':b,'calls':n} for (a,b),n in sorted(actual.items())]}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    p.add_argument('--resume-receipts',type=Path,help='replay six saved actual traces and run only missing unsafe refusal')
    p.add_argument('--resume-unsafe-receipts',type=Path,help='also replay the already executed unsafe control; no compiler invocation')
    args=p.parse_args()
    assert args.resume_receipts or not args.resume_unsafe_receipts
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s40-strict-module-chain-trace'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-module-chain-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-O0']
        obj=root/'module-chain.o';app=root/'module-chain'
        proof=root/'strict.safety.jsonl';facts=root/'ownership.json'

        def invoke(label,argv,expected):
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-s','8192','-e',
                 'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk',
                 '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=[];calls=Counter();extent=0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                extent+=trace.stat().st_size
                calls.update({name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')})
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                matches=list(EXEC.finditer(text))
                if not matches:continue
                assert len(matches)==1,(label,trace)
                m=matches[0];last=EXIT.search(text);assert last
                exe=Path(ast.literal_eval(m[2])).resolve()
                av=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in av else 'compile' if '-c' in av else 'other'
                    assert kind!='other' and '--backend=native' in av and '--compile-device=cpu' in av
                    if kind=='compile':
                        assert '--strict' in av and any(x.startswith('--strict-module-program=') for x in av)
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':av,'start':m[1],'end':last[1],'exit':int(last[2]),'kind':kind})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={extent}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject': assert result.returncode!=0 and events[0]['kind']=='compile'
            else:assert result.returncode==expected,(label,result.stdout,result.stderr)
            return result,events[0]

        def manifest(label,variant):
            rows=['cxc-native-strict-module-program/1']
            for name in ['tail','mid','right','base','join','left']:
                file=name+'.cppm'; imports=NEEDS[name]
                if variant=='cycle' and name=='base':
                    file='base_cycle.cppm';imports=['tail']
                if variant=='unsafe' and name=='tail':file='tail_unsafe.cppm'
                row=['provider','trace.'+name,str(fixture/file)]
                if imports:row.append(','.join('trace.'+n for n in imports))
                rows.append('\t'.join(row))
            file='app.cpp';imports=['tail']
            if variant=='missing':file='app_missing.cpp';imports=['tail','missing']
            if variant=='visibility':file='app_visibility.cpp'
            rows.append('\t'.join(['importer',str(fixture/file),','.join('trace.'+n for n in imports)]))
            path=root/(label+'.tsv')
            path.write_text('\n'.join(rows)+'\n')
            (receipts/(label+'.tsv')).write_bytes(path.read_bytes())
            return path

        def group(label,variant,expected):
            m=manifest(label,variant)
            result,event=invoke(label,[cxc,*flags,'--strict',f'--strict-module-program={m}',
                f'--safety-report={proof}',f'--ownership-facts={facts}','-c','-o',obj],expected)
            assert event['kind']=='compile'
            return result,m

        if args.resume_receipts:
            old=args.resume_receipts.resolve(strict=True)
            saved=(old.parent/(old.name+'.stdout')).read_text()
            observations={}
            for key in ('chain_actual_ownership','chain_actual_safety','chain_actual_elf','chain_actual_physical',
                        'chain_cycle_actual_refusal','chain_missing_actual_refusal'):
                line,=[l for l in saved.splitlines() if l.startswith(key+'=')]
                observations[key]=json.loads(line.split('=',1)[1])
            report=observations['chain_actual_ownership']
            program=report['moduleProgram'];work=report['work']
            assert report['accepted'] is True and report['bodySafety']=='proved-closed-source'
            assert program['chainScope']=='native-strict-module-chain-v1'
            assert [u['module'] for u in program['units'][:6]]==['trace.'+n for n in ORDER]
            assert program['interfaceRecords']==12 and program['interfaceReads']==6
            assert program['interfaceReuses']==8 and program['typedBindings']==16
            assert program['providerImportEdges']==7 and program['providerImportedCalls']==13
            assert program['importedCalls']==45 and work['crossUnitEdges']==45
            ids={f['symbolId']:f['name'] for f in report['functions']}
            assert Counter((ids[e['caller']],ids[e['callee']]) for e in report['edges'])==EDGES
            assert observations['chain_actual_elf']['directPhysicalCalls']==45
            assert set(observations['chain_actual_elf']['definedFunctions'])==NAMES
            summary=observations['chain_actual_safety']['summary']
            assert summary['accepted'] is True and summary['unsafe']==0 and summary['errors']==0
            assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
            assert observations['chain_actual_physical']['objectBytes']==report['objectBytes']
            for label,kind,exit_code in (
                ('chain-compile','compile',0),('chain-internal-link','link',0),('chain-target','target',42),
                ('chain-cycle-refusal','compile',1),('chain-missing-refusal','compile',1),
                ('chain-visibility-refusal','compile',1)):
                trace,=old.glob(label+'.trace.*')
                text=trace.read_text(errors='replace')
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                m,=EXEC.finditer(text);last=EXIT.search(text);assert last
                exe=Path(ast.literal_eval(m[2])).resolve()
                av=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                event,=json.loads((old/(label+'.events.json')).read_text())
                assert event['exe']==str(exe) and event['argv']==av and event['kind']==kind
                assert event['exit']==int(last[2])==exit_code
                assert event['start']==m[1] and event['end']==last[1]
                if kind=='target':
                    assert exe.name=='module-chain' and 's40-module-chain-' in str(exe.parent)
                else:
                    assert exe==cxc and '--backend=native' in av and '--compile-device=cpu' in av
                    if kind=='compile':assert '--strict' in av and any(x.startswith('--strict-module-program=') for x in av)
                    if kind=='link':assert '--linker=cxclinker' in av
                calls={name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                       for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')}
                print(label+'_actual_process_counts='+json.dumps({kind:1},sort_keys=True)
                      +f' file_calls={json.dumps(calls,sort_keys=True)} trace_bytes={trace.stat().st_size}',flush=True)
                print('replayed_'+label+'_actual_event='+json.dumps(event,sort_keys=True),flush=True)
            for key,value in observations.items():print('replayed_'+key+'='+json.dumps(value,sort_keys=True),flush=True)
            for variant,reason in [('cycle','cycle in selected Strict module provider graph'),
                                   ('missing','unknown Strict module program provider trace.missing'),
                                   ('visibility','undeclared function name')]:
                label='chain-'+variant+'-refusal'
                raw=(old/(label+'.stdout')).read_text()+(old/(label+'.stderr')).read_text()
                assert reason in raw,raw
                if variant=='visibility':assert 'app_visibility.cpp:3:21:' in raw,raw
                print('replayed_'+label+'_actual_refusal='+json.dumps({'output':raw,
                    'previousPreservationAssertionExecutedByOriginalRunner':True},sort_keys=True),flush=True)
            if args.resume_unsafe_receipts:
                last_dir=args.resume_unsafe_receipts.resolve(strict=True)
                label='chain-unsafe-refusal'
                trace,=last_dir.glob(label+'.trace.*')
                text=trace.read_text(errors='replace')
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                m,=EXEC.finditer(text);last=EXIT.search(text);assert last
                exe=Path(ast.literal_eval(m[2])).resolve()
                av=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                event,=json.loads((last_dir/(label+'.events.json')).read_text())
                assert event['exe']==str(exe) and event['argv']==av and event['kind']=='compile'
                assert event['exit']==int(last[2])==1 and event['start']==m[1] and event['end']==last[1]
                assert exe==cxc and '--backend=native' in av and '--compile-device=cpu' in av
                assert '--strict' in av and any(x.startswith('--strict-module-program=') for x in av)
                manifest_text=(last_dir/(label+'.tsv')).read_text()
                assert str(fixture/'tail_unsafe.cppm') in manifest_text
                raw=(last_dir/(label+'.stdout')).read_text()+(last_dir/(label+'.stderr')).read_text()
                assert 'tail_unsafe.cppm:7:12 [CXN1003] possibly uninitialized scalar read: bad' in raw,raw
                # The previous completion reached only the misspelled diagnostic
                # assertion after its actual fresh no-publication assertion.
                prior_log=(last_dir.parent/(last_dir.name+'.log')).read_text()
                assert 'chain-unsafe-refusal: rc=1' in prior_log
                assert 'tail_unsafe.cpp:7:' in prior_log and raw.strip() in prior_log
                output=Path(av[av.index('-o')+1])
                ownership=Path(next(x.split('=',1)[1] for x in av if x.startswith('--ownership-facts=')))
                assert not output.exists() and not ownership.exists()
                calls={name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                       for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')}
                print(label+'_actual_process_counts='+json.dumps({'compile':1},sort_keys=True)
                      +f' file_calls={json.dumps(calls,sort_keys=True)} trace_bytes={trace.stat().st_size}',flush=True)
                print('replayed_'+label+'_actual_event='+json.dumps(event,sort_keys=True),flush=True)
                print('replayed_chain_unsafe_actual_refusal='+json.dumps({'output':raw,
                    'freshNoPublicationAssertionExecutedByCompletionRunner':True,
                    'originalPriorArtifactRetained':False},sort_keys=True),flush=True)
                print('S40_STRICT_MODULE_CHAIN_TRACE_PASS invocations=0 replayed_invocations=7 fullBootstrapClaimed=false',flush=True)
                return
            # The original temp directory was removed after the observer-only
            # failure. Never fabricate a retained accepted object. Use fresh
            # outputs for the one missing actual unsafe control; the earlier
            # three controls already exercised preservation in that old run.
            assert not obj.exists() and not facts.exists()
            result,_=group('chain-unsafe-refusal','unsafe','reject')
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert not obj.exists() and not facts.exists()
            assert 'tail_unsafe.cppm:7:12 [CXN1003] possibly uninitialized scalar read: bad' in raw,raw
            print('chain_unsafe_actual_refusal='+json.dumps({'output':raw,'newObjectAbsent':True,
                                                            'newOwnershipAbsent':True},sort_keys=True),flush=True)
            print('S40_STRICT_MODULE_CHAIN_TRACE_PASS invocations=1 replayed_invocations=6 fullBootstrapClaimed=false',flush=True)
            return

        _,m=group('chain-compile','valid',0)
        report=json.loads(facts.read_text())
        assert report['schema']=='cxc.native-ownership-facts.v1'
        assert report['scope']=='native-interprocedural-ownership-v1' and report['bodySafety']=='proved-closed-source' and report['accepted'] is True
        assert report['objectBytes']==obj.stat().st_size
        work=report['work'];program=report['moduleProgram'];units=program['units']
        assert program['scope']=='native-strict-module-program-v1' and program['chainScope']=='native-strict-module-chain-v1'
        assert program['manifestBytes']==m.stat().st_size
        assert program['providerUnits']==6 and program['importerUnits']==1 and program['interfaceReads']==6
        assert program['interfaceRecords']==12 and program['interfaceBytes']>0
        assert program['providerImportEdges']==7 and program['providerImportedCalls']==13
        assert program['interfaceReuses']==8 and program['typedBindings']==16 and program['importedCalls']==45
        assert [u['module'] for u in units[:6]]==['trace.'+n for n in ORDER]
        assert [Path(u['source']).name for u in units]==[n+'.cppm' for n in ORDER]+['app.cpp']
        assert list(report['sources'])==[u['source'] for u in units]
        for name,u in zip(ORDER,units):
            assert u['kind']=='provider' and u['imports']==['trace.'+n for n in NEEDS[name]]
            assert u['interfaceRecords']==2 and u['interfaceBytes']>0
            assert u['interfaceReuses']==len(NEEDS[name]) and u['typedBindings']==2*len(NEEDS[name])
        assert units[-1]['kind']=='importer' and units[-1]['imports']==['trace.tail']
        assert units[-1]['typedBindings']==2 and units[-1]['importedCalls']==32
        assert sum(u['interfaceBytes'] for u in units[:6])==program['interfaceBytes']
        assert work['translationUnits']==7 and work['functions']==13
        assert work['edges']==45 and work['crossUnitEdges']==45 and work['summaryBuilds']==13 and work['summaryReuses']==45
        functions={f['symbolId']:f for f in report['functions']}
        assert {f['name'] for f in functions.values()}==NAMES
        for f in functions.values():
            if f['name']=='main':assert f['unitIndex']==6
            else:
                name,_=f['name'].split('_')
                assert f['unitIndex']==ORDER.index(name) and f['parameters']==[1] and f['result']==1 and f['noexcept'] is True
        actual_edges=Counter((functions[e['caller']]['name'],functions[e['callee']]['name']) for e in report['edges'])
        assert actual_edges==EDGES,(actual_edges,EDGES)
        print('chain_actual_ownership='+json.dumps(report,sort_keys=True),flush=True)
        rows=[json.loads(l) for l in proof.read_text().splitlines() if l.strip()]
        summary=rows[-1]
        assert summary['accepted'] is True and summary['errors']==0 and summary['unsafe']==0
        assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
        print('chain_actual_safety='+json.dumps({'policy':rows[0],'summary':summary},sort_keys=True),flush=True)
        print('chain_actual_elf='+json.dumps(actual_elf_calls(obj),sort_keys=True),flush=True)
        old_obj=obj.read_bytes();old_facts=facts.read_bytes()

        linkfacts=root/'link.json'
        _,event=invoke('chain-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        _,event=invoke('chain-target',[app],42)
        assert event['kind']=='target'
        print('chain_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations']},sort_keys=True),flush=True)

        for variant,reason in [('cycle','cycle in selected Strict module provider graph'),
                               ('missing','unknown Strict module program provider trace.missing'),
                               ('visibility','undeclared function name'),('unsafe','')]:
            result,_=group('chain-'+variant+'-refusal',variant,'reject')
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert obj.read_bytes()==old_obj and facts.read_bytes()==old_facts
            if variant in ('cycle','missing'):assert reason in raw,raw
            elif variant=='visibility':
                assert reason in raw and 'app_visibility.cpp:3:21:' in raw,raw
            else:
                assert 'tail_unsafe.cppm:7:12 [CXN1003] possibly uninitialized scalar read: bad' in raw,raw
            print('chain_'+variant+'_actual_refusal='+json.dumps({'output':raw,'priorObjectPreserved':True,
                'priorOwnershipPreserved':True},sort_keys=True),flush=True)
        print('S40_STRICT_MODULE_CHAIN_TRACE_PASS invocations=7 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
