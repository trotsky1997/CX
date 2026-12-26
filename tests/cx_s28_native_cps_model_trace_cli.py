#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real CPS metadata selection, normalization and export process trace."""
import argparse
import ast
import copy
import json
import os
import re
import subprocess
import tempfile
import time
from collections import Counter
from decimal import Decimal
from pathlib import Path

STRING=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+STRING+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cx=args.cx.resolve(strict=True)
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s28-cps-model-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        home=root/'home'
        home.mkdir()
        env={k:v for k,v in os.environ.items() if not (k.startswith('CX_') or k.startswith('CPS_'))}
        env.update(HOME=str(home),NO_COLOR='1',LC_ALL='C')
        branches=[f'branch{i:02}' for i in range(32)]

        def write(path,value):
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text(json.dumps(value,indent=2)+'\n',encoding='utf-8')
            return path

        def package(name,components,requires=None,version='1.2.0',platform=None,defaults=None):
            document={'name':name,'cps_version':'0.15','cps_path':'@prefix@/cps','version':version,
                      'compat_version':version,'components':components,'configurations':['Debug','Release']}
            if requires is not None:
                document['requires']=requires
            if platform is not None:
                document['platform']=platform
            if defaults is not None:
                document['default_components']=defaults
            return document

        root_components={'api':{'type':'interface','requires':[':'+name+'@@' for name in branches],
                                 'includes':['@prefix@/include/api'],'definitions':{'*':{'API':'1'}}},
                         'unselected':{'type':'interface','includes':['@prefix@/unselected'],
                                       'definitions':{'*':{'UNSELECTED':'1'}}}}
        for name in branches:
            index=int(name[-2:])
            root_components[name]={'type':'interface','requires':['Common:core@@'],
                'link_requires':['Support:aux@@'],'includes':['@prefix@/include/branches'],
                'definitions':{'*':{name.upper():str(index)}}}
        root_metadata=package('Bundle',root_components,
            requires={'Common':{'version':'>=1.0.0 && <2.0.0'},'Support':{'version':'1.2.0'}},defaults=['api'])
        root_file=write(root/'bundle/cps/Bundle.cps',root_metadata)
        common_components={'core':{'type':'interface',
            'includes':['@prefix@/include/common'],
            'definitions':{'*':{'COMMON':'1'},'cpp':{'COMMON_CPP':'1'}},
            'configurations':{'Debug':{'compile_flags':['-DCOMMON_DEBUG']},'Release':{'compile_flags':['-DCOMMON_RELEASE']}}},
            'unused':{'type':'interface','includes':['@prefix@/unselected'],'definitions':{'*':{'UNUSED_COMMON':'1'}}}}
        platform={'isa':'x86_64','kernel':'linux'}
        common=package('Common',common_components,platform=platform,defaults=['core'])
        wrong_target=copy.deepcopy(common)
        wrong_target['platform']['isa']='aarch64'
        wrong_ver=copy.deepcopy(common)
        wrong_ver['version']=wrong_ver['compat_version']='0.9.0'
        common_bad_arch=write(root/'common-wrong-arch/cps/Common.cps',wrong_target)
        common_bad_version=write(root/'common-wrong-version/cps/Common.cps',wrong_ver)
        common_file=write(root/'common/cps/Common.cps',common)
        support=package('Support',{'aux':{'type':'archive',
            'includes':['@prefix@/include/link-only-private'],
            'definitions':{'*':{'LINK_ONLY_PRIVATE':'1'}},
            'configurations':{'Debug':{'location':'@prefix@/lib/support_debug.a'},
                              'Release':{'location':'@prefix@/lib/support_release.a'}}},
            'unused':{'type':'interface'}},defaults=['aux'])
        support_file=write(root/'support/cps/Support.cps',support)
        # Metadata-only declarations; artifact files are deliberately absent.
        # There is no installation or materialization in this stage.
        extra_files=[common_bad_arch,common_bad_version,common_file,support_file]
        unrelated=write(root/'unrelated/cps/Unused.cps',
                        package('Unused',{'ignored':{'type':'interface'}},defaults=['ignored']))
        # Ambient paths must never become an implicit descriptor fallback.
        env['CPS_PATH']=str(unrelated.parent)
        env['CPS_PREFIX_PATH']=str(unrelated.parent.parent)

        def audit(prefix,label):
            events,file_calls,bytes_total=[],Counter(),0
            successful_local=[]
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                bytes_total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
                file_calls.update({name:len(re.findall(r'\b'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64')})
                for line in text.splitlines():
                    # Count actual descriptor file reads/open attempts through
                    # syscalls, not incidental text printed in JSON.
                    if re.search(r'\b(?:openat|newfstatat|statx|readlink)\(',line):
                        assert 'Unused.cps' not in line and 'support_debug.a' not in line and 'support_release.a' not in line, line
                        assert '/sysroot/' not in line and '/bin/cxc' not in line,line
                        if '.cps"' in line and 'openat(' in line and re.search(r'=\s*[0-9]+$',line):
                            successful_local.append(line)
                matches=list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name)
                m=matches[0];last=EXIT.search(text)
                assert last and Path(ast.literal_eval(m[2])).resolve()==cx,(label,trace.name)
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                assert argv[1:3]==['interop','cps'],argv
                events.append({'argv':argv,'start':m[1],'end':last[1],'exit':int(last[2]),
                               'pid':trace.name.rsplit('.',1)[-1]})
            assert len(events)==1,events
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            (receipts/f'{label}.descriptor.opens.json').write_text(json.dumps(successful_local,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts={"cx":1}'+f' file_calls={json.dumps(dict(file_calls),sort_keys=True)}'
                  +f' trace_bytes={bytes_total} descriptor_open_events={len(successful_local)}',flush=True)
            return events,successful_local

        def invoke(label,argv,expected=0):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            command=[cx,'interop','cps',*map(str,argv)]
            call=[args.strace,'-ff','-ttt','-s','8192','-e',
                  'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64',
                  '-o',str(prefix),*map(str,command)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            _,opens=audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0,(command,result.stdout,result.stderr)
            else:
                assert result.returncode==expected,(command,result.returncode,result.stdout,result.stderr)
            return result,opens


        def inspect(label,file,expected_components):
            result,opens=invoke(label,['inspect','--from',file,'--json'])
            doc=json.loads(result.stdout)
            assert doc['format']=='cx.cps.package/1' and doc['modelScope']=='native-cps-model-v1'
            assert doc['metadataOnly'] is True and doc['materialized'] is False and doc['consumptionAllowed'] is False
            assert doc['source']['descriptor']==str(file) and doc['prefix']==str(file.parent.parent)
            assert doc['cps_version']=='0.15' and set(doc['components'])==set(expected_components)
            work=doc['work']
            assert work['descriptorFiles']==1 and work['descriptorBytes']==file.stat().st_size
            assert work['components']==len(expected_components) and work['jsonNodes']>0 and work['maxJsonDepth']<=64
            assert work['directoryEntries']>=0
            print(label+'_actual_model='+json.dumps(work,sort_keys=True),flush=True)
            return doc

        actual=inspect('inspect-bundle',root_file,root_components)
        assert actual['default_components']==['api'] and actual['configurations']==['Debug','Release']
        assert actual['requirements']==root_metadata['requires']

        def resolve_args(file,configuration,extras=extra_files,component='Bundle:api'):
            argv=['resolve','--from',file,'--component',component,'--configuration',configuration,
                  '--target','linux-x64','--language','cpp','--json']
            for extra in extras:
                argv+=['--package-file',extra]
            return argv

        def observe_resolution(label,file,configuration):
            argv=resolve_args(file,configuration)
            result,opens=invoke(label,argv)
            doc=json.loads(result.stdout)
            assert doc['format']=='cx-cps-resolution/1' and doc['modelScope']=='native-cps-model-v1'
            assert doc['metadataOnly'] is True and doc['materialized'] is False and doc['consumptionAllowed'] is False
            assert all(value==0 for value in doc['searchWork'].values())
            inputs=doc['modelInputs']
            expected_files=[file,*extra_files]
            assert {row['descriptor'] for row in inputs}==set(map(str,expected_files)) and len(inputs)==len(expected_files)
            parse_work=doc['modelInputWork']
            assert parse_work['descriptorFiles']==len(expected_files)
            assert parse_work['descriptorBytes']==sum(f.stat().st_size for f in expected_files)
            assert parse_work['components']==len(root_components)+8 and parse_work['ignoredComponents']==0
            assert sum(row['work']['descriptorBytes'] for row in inputs)==parse_work['descriptorBytes']
            work=doc['work']
            assert work['componentSelections']==35 and work['componentSelectionReuses']==65,work
            assert work['platformChecks']==5 and work['platformReuses']==94,work
            assert work['referenceVisits']==97 and work['dependencyEdges']==96,work
            print(label+'_actual_model_inputs='+json.dumps(parse_work,sort_keys=True),flush=True)
            selected=doc['selected']
            rows={row['name']:row for row in selected}
            expected={'Bundle:api',*(f'Bundle:{name}' for name in branches),'Common:core','Support:aux'}
            assert set(rows)==expected and len(selected)==len(expected)
            assert all(row['configuration']==configuration for row in selected)
            assert rows['Common:core']['descriptor']==str(common_file) and rows['Common:core']['version']=='1.2.0'
            assert rows['Support:aux']['descriptor']==str(support_file)
            assert rows['Support:aux']['compile'] is False and rows['Support:aux']['link'] is True
            assert all(row['compile'] is True and row['link'] is True for name,row in rows.items() if name!='Support:aux')
            order=[row['name'] for row in selected]
            assert all(order.index('Bundle:api')<order.index('Bundle:'+name)<order.index('Common:core') for name in branches)
            assert all(order.index('Bundle:'+name)<order.index('Support:aux') for name in branches)
            usage=doc['usage']
            base=file.parent.parent
            assert set(usage['includes'])=={str(base/'include/api'),str(base/'include/branches'),str(common_file.parent.parent/'include/common')}
            definitions={'API=1','COMMON=1','COMMON_CPP=1',*(f'{name.upper()}={i}' for i,name in enumerate(branches))}
            assert set(usage['definitions'])==definitions and len(usage['definitions'])==len(definitions)
            assert usage['compile_flags']==['-DCOMMON_'+configuration.upper()]
            link_path=str(support_file.parent.parent/'lib'/('support_'+configuration.lower()+'.a'))
            assert usage['link_libraries']==[link_path],usage
            assert not Path(link_path).exists()
            # Actual descriptor files should be read for the authored model and
            # never by artifact materialization. Preserve the real usage rows.
            print(label+'_actual_selection='+json.dumps({'selected':len(selected),'usageIncludes':len(usage['includes']),
               'usageDefinitions':len(usage['definitions']),'usageLinkLibraries':len(usage['link_libraries']),
               'commonVersion':rows['Common:core']['version'],'configuration':configuration},sort_keys=True),flush=True)
            print(label+'_actual_work='+json.dumps(doc['work'],sort_keys=True),flush=True)
            return doc

        debug=observe_resolution('resolve-debug',root_file,'Debug')
        release=observe_resolution('resolve-release',root_file,'Release')
        assert debug['usage']['compile_flags']!=release['usage']['compile_flags']
        assert debug['usage']['link_libraries']!=release['usage']['link_libraries']

        relocated=root/'relocated/cps/Bundle.cps'
        relocated.parent.mkdir(parents=True)
        result,_=invoke('export-relocatable',['export','--from',root_file,'--out',relocated,'--json'])
        exported=json.loads(relocated.read_text())
        assert exported['cps_version']=='0.15' and exported['name']=='Bundle'
        assert exported['cps_path']=='@prefix@/cps' and 'prefix' not in exported
        assert exported['components']==root_metadata['components'] and exported['requires']==root_metadata['requires']
        print('export_physical='+json.dumps({'inputBytes':root_file.stat().st_size,'outputBytes':relocated.stat().st_size,
              'components':len(exported['components'])},sort_keys=True),flush=True)
        inspect('inspect-relocated',relocated,root_components)
        observed=observe_resolution('resolve-relocated-debug',relocated,'Debug')
        assert str(relocated.parent.parent/'include/api') in observed['usage']['includes']
        assert str(root_file.parent.parent/'include/api') not in observed['usage']['includes']

        def reject(label,argv,reason):
            result,_=invoke(label,argv,'reject')
            raw=(result.stdout+result.stderr).decode(errors='replace')
            assert reason in raw,(label,reason,raw)
            print(label+'_actual_refusal='+raw.strip(),flush=True)
            return result

        # Unselected recognized component is still structural metadata,
        # whereas unknown types must never become selectable.
        unknown=copy.deepcopy(root_metadata)
        unknown['components']['future']={'type':'future-cps-component'}
        unknown_file=write(root/'unknown/cps/Bundle.cps',unknown)
        result,_=invoke('inspect-unknown-component',['inspect','--from',unknown_file,'--json'])
        doc=json.loads(result.stdout)
        assert doc['work']['ignoredComponents']==1 and 'future' not in doc['components']
        reject('unknown-component-selection',resolve_args(unknown_file,'Debug',component='Bundle:future'),'future')
        reject('unknown-configuration',resolve_args(root_file,'Nonexistent'),'configuration')

        cycling=copy.deepcopy(root_metadata)
        cycling['components']['branch00']['requires']=[':api@@']
        cycling_file=write(root/'cycle/cps/Bundle.cps',cycling)
        reject('component-cycle',resolve_args(cycling_file,'Debug'),'cycle')

        # The missing explicit Common descriptors must not trigger an
        # ambient CPS_PATH, host SDK, or package retrieval.
        reject('missing-explicit-package',resolve_args(root_file,'Debug',extras=[support_file]),'Common')
        reject('explicit-backend-refusal',resolve_args(root_file,'Debug')+['--backend','cxc'],
               'CPS model operations do not select a compiler backend')

        invalid=copy.deepcopy(root_metadata)
        invalid['components']['unselected']['type']='archive'
        invalid_file=write(root/'invalid/cps/Bundle.cps',invalid)
        previous=relocated.read_bytes()
        reject('invalid-export-preserves',['export','--from',invalid_file,'--out',relocated,'--json'],'location')
        assert relocated.read_bytes()==previous
        assert not (support_file.parent.parent/'lib').exists()
        print(f'S28_CPS_MODEL_TRACE_PASS invocations={count} authored_branches={len(branches)} selected_components={len(branches)+3}',flush=True)


if __name__=='__main__':
    main()

