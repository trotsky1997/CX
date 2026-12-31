#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual same-package support source group Strict module and physical call evidence."""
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
ORDER=['base','mid','tail']
SUPPORT_ORDER=['tail_guard','base_value','mid_guard','tail_value','base_guard','mid_value']
NEEDS={'base':[],'mid':['base'],'tail':['mid']}
EDGES=Counter({
    ('base_value','base_value_impl'):1,('base_guard','base_guard_impl'):1,
    ('mid_value','base_value'):1,('mid_value','mid_value_impl'):1,
    ('mid_guard','base_guard'):1,('mid_guard','mid_guard_impl'):1,
    ('tail_value','mid_value'):1,('tail_value','tail_value_impl'):1,
    ('tail_guard','mid_guard'):1,('tail_guard','tail_guard_impl'):1,
    ('main','tail_value'):16,('main','tail_guard'):16})
NAMES={name+'_'+suffix for name in ORDER for suffix in ('value','guard','value_impl','guard_impl')}|{'main'}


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
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s40-module-source-group-trace'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-module-source-group-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-O0']
        obj=root/'module-source-group.o';app=root/'module-source-group'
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
            rows=['cxc-native-strict-module-program/2']
            for name in ['tail','mid','base']:
                file=name+'.cppm'; imports=NEEDS[name]
                if variant=='wrong-package' and name=='tail':file='tail_wrong_package.cppm'
                rows.append('\t'.join(['provider',name+'pkg','multigroup.'+name,str(fixture/file),
                                       ','.join('multigroup.'+n for n in imports) if imports else '-']))
            for name in SUPPORT_ORDER:
                owner=name.split('_',1)[0]
                file=name+'_support.cpp'
                if variant=='unsafe' and name=='tail_guard':file='tail_guard_unsafe_support.cpp'
                rows.append('\t'.join(['support',owner+'pkg',str(fixture/file)]))
            rows.append('\t'.join(['importer','apppkg',str(fixture/'app.cpp'),'multigroup.tail']))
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

        _,m=group('source-group-compile','valid',0)
        report=json.loads(facts.read_text())
        assert report['schema']=='cxc.native-ownership-facts.v1'
        assert report['scope']=='native-interprocedural-ownership-v1' and report['bodySafety']=='proved-closed-source' and report['accepted'] is True
        assert report['objectBytes']==obj.stat().st_size
        work=report['work'];program=report['moduleProgram'];units=program['units']
        assert program['scope']=='native-strict-module-program-v1'
        assert program['groupScope']=='native-strict-module-source-groups-v1'
        assert program['manifestBytes']==m.stat().st_size
        assert program['supportUnits']==6 and program['providerUnits']==3 and program['importerUnits']==1
        assert program['interfaceReads']==3 and program['interfaceRecords']==6 and program['interfaceBytes']>0
        assert program['providerImportEdges']==2 and program['providerImportedCalls']==4
        assert program['interfaceReuses']==3 and program['typedBindings']==6 and program['importedCalls']==36
        assert program['supportBindings']==6 and program['supportCalls']==6
        expected_sources=[n+'_support.cpp' for n in SUPPORT_ORDER]+[n+'.cppm' for n in ORDER]+['app.cpp']
        assert [Path(u['source']).name for u in units]==expected_sources
        assert list(report['sources'])==[u['source'] for u in units]
        for name,u in zip(SUPPORT_ORDER,units[:6]):
            owner=name.split('_',1)[0]
            assert u['kind']=='support' and u['package']==owner+'pkg'
            assert u['interfaceRecords']==0 and u['interfaceBytes']==0 and u['supportFunctions']==1
            assert u['supportBindings']==0 and u['supportCalls']==0
        for name,u in zip(ORDER,units[6:9]):
            assert u['kind']=='provider' and u['package']==name+'pkg' and u['module']=='multigroup.'+name
            assert u['imports']==['multigroup.'+n for n in NEEDS[name]]
            assert u['interfaceRecords']==2 and u['interfaceBytes']>0
            assert u['interfaceReuses']==len(NEEDS[name]) and u['typedBindings']==2*len(NEEDS[name])
            assert u['supportBindings']==2 and u['supportCalls']==2 and u['supportFunctions']==0
        assert units[-1]['kind']=='importer' and units[-1]['package']=='apppkg'
        assert units[-1]['imports']==['multigroup.tail'] and units[-1]['typedBindings']==2 and units[-1]['importedCalls']==32
        assert units[-1]['supportBindings']==0 and units[-1]['supportCalls']==0 and units[-1]['supportFunctions']==0
        assert sum(u['interfaceBytes'] for u in units[6:9])==program['interfaceBytes']
        assert work['translationUnits']==10 and work['functions']==13
        assert work['edges']==42 and work['crossUnitEdges']==42 and work['summaryBuilds']==13 and work['summaryReuses']==42
        assert program['importedCalls']+program['supportCalls']==work['crossUnitEdges']
        functions={f['symbolId']:f for f in report['functions']}
        assert {f['name'] for f in functions.values()}==NAMES
        for f in functions.values():
            if f['name']=='main':assert f['unitIndex']==9
            else:
                if f['name'].endswith('_impl'):
                    index=SUPPORT_ORDER.index(f['name'][:-5])
                else:index=6+ORDER.index(f['name'].split('_')[0])
                assert f['unitIndex']==index and f['parameters']==[1] and f['result']==1 and f['noexcept'] is True
        actual_edges=Counter((functions[e['caller']]['name'],functions[e['callee']]['name']) for e in report['edges'])
        assert actual_edges==EDGES,(actual_edges,EDGES)
        print('source_group_actual_ownership='+json.dumps(report,sort_keys=True),flush=True)
        rows=[json.loads(l) for l in proof.read_text().splitlines() if l.strip()]
        summary=rows[-1]
        assert summary['accepted'] is True and summary['errors']==0 and summary['unsafe']==0
        assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
        print('source_group_actual_safety='+json.dumps({'policy':rows[0],'summary':summary},sort_keys=True),flush=True)
        print('source_group_actual_elf='+json.dumps(actual_elf_calls(obj),sort_keys=True),flush=True)
        old_obj=obj.read_bytes();old_facts=facts.read_bytes()

        linkfacts=root/'link.json'
        _,event=invoke('source-group-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        _,event=invoke('source-group-target',[app],42)
        assert event['kind']=='target'
        print('source_group_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations']},sort_keys=True),flush=True)

        for variant in ('wrong-package','unsafe'):
            result,_=group('source-group-'+variant+'-refusal',variant,'reject')
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert obj.read_bytes()==old_obj and facts.read_bytes()==old_facts
            if variant=='wrong-package':
                assert 'Strict module provider support declaration has no matching prior same-package definition' in raw and 'tail_wrong_package.cppm:6:' in raw,raw
            else:
                assert 'tail_guard_unsafe_support.cpp:4:' in raw and ('CXN1003' in raw or 'uninitialized' in raw),raw
            print('source_group_'+variant+'_actual_refusal='+json.dumps({'output':raw,'priorObjectPreserved':True,
                'priorOwnershipPreserved':True},sort_keys=True),flush=True)
        print('S40_MODULE_SOURCE_GROUP_TRACE_PASS invocations=5 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
