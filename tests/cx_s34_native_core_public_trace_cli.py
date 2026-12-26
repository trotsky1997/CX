#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual installed Native Core public headers and named module consumption."""
import argparse
import ast
import json
import os
import re
import subprocess
import tempfile
import time
from collections import Counter
from decimal import Decimal
from pathlib import Path
from s17_native_provider_observe import read_bmi
from s11_native_machine_elf import read_tables, defined_function, call_relocations

STRING=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+STRING+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True)
    fixture=Path(__file__).resolve().parent/'fixtures/s34-core-public'
    sdk=cxc.parent.parent
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s34-core-public-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-O0']
        targets=set()

        def audit(prefix,label):
            events,file_calls,total=[],Counter(),0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
                file_calls.update({name:len(re.findall(r'\b'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk')})
                for line in text.splitlines():
                    if re.search(r'\b(?:openat|newfstatat|statx|readlink)\(',line):
                        # No undeclared host C++ standard library fallback.
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line),(label,line)
                matches=list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name)
                m=matches[0];last=EXIT.search(text)
                assert last,(label,trace.name)
                exe=Path(ast.literal_eval(m[2])).resolve()
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in argv else 'compile' if '-c' in argv else 'query'
                    if kind!='query':
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv
                    else:
                        assert argv[1:3]==['sdk','inspect']
                else:
                    assert exe in targets,(label,exe)
                    kind='target'
                event={'exe':str(exe),'argv':argv,'start':m[1],'end':last[1],
                       'exit':int(last[2]),'kind':kind,'pid':trace.name.rsplit('.',1)[-1]}
                assert Decimal(event['end'])>=Decimal(event['start'])
                events.append(event)
            assert len(events)==1,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(file_calls),sort_keys=True)} trace_bytes={total}',flush=True)
            return events[0]

        def invoke(label,argv,expected):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            call=[args.strace,'-ff','-ttt','-yy','-s','8192','-e',
                'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk',
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            event=audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0 and event['kind'] in ('compile','query'),(label,result)
            else:
                assert result.returncode==expected,(label,argv,result.stdout,result.stderr)
            return result,event

        include_root=sdk/'sysroot/usr/lib/cxc/core-headers/include'
        core_bmi=sdk/'sysroot/usr/lib/cxc/modules/cx.core.bmi'
        core_obj=sdk/'sysroot/usr/lib/cxc/modules/cx.core.obj'
        optional_other=sdk/'sysroot/usr/lib/cxc/modules/cx.sdk.bmi'
        expected_symbols={'cx_core_byte_in_range','cx_core_capacity_in_range'}

        def trace_opens(label,path):
            # Actual per-PID CXC open calls, not the observer's own reads.
            return sum(1 for trace in receipts.glob(label+'.trace.*')
                       for line in trace.read_text(errors='replace').splitlines()
                       if 'openat(' in line and str(path) in line and re.search(r'= [0-9]+(?:<[^>]*>)?$',line))

        def inspect(label,components,expected):
            result,_=invoke(label,[cxc,'sdk','inspect','--root',sdk,'--target','linux-x64','--json',
                                  *[arg for component in components for arg in ('--component',component)]],0)
            report=json.loads(result.stdout)
            assert report['accepted'] is True and report['backend']=='native' and report['frontend']=='CXCfronted'
            assert report['assemblyScope']=='native-sdk-components-v1'
            assert report['capabilities']['corePackagingScope']=='native-core-package-v1'
            assert report['root']==str(sdk) and report['target']=='linux-x64'
            assert report['selectedComponents']==expected,report
            assert set(expected)<=set(report['installedComponents'])
            print(label+'_actual_discovery='+json.dumps({'installed':report['installedComponents'],
                'selected':report['selectedComponents'],'work':report['work']},sort_keys=True),flush=True)
            return report

        core=inspect('sdk-core-only',[],['core'])
        assert all(core['work'][k]==0 for k in
            ('coreHeaderFiles','coreHeaderBytes','coreModuleBmiBytes','coreModuleObjectBytes','coreModuleRecords'))
        assert not trace_opens('sdk-core-only',include_root) and not trace_opens('sdk-core-only',core_bmi)
        headers=inspect('sdk-selected-headers',['core-headers'],['core','core-headers'])
        assert headers['work']['coreHeaderFiles']==25 and headers['work']['coreHeaderBytes']==0
        assert headers['work']['coreModuleRecords']==0 and not trace_opens('sdk-selected-headers',core_bmi)
        selected=inspect('sdk-selected-module',['core-module'],['core','core-headers','core-module'])
        work=selected['work']
        assert work['coreHeaderFiles']==25 and work['coreHeaderBytes']==0
        assert work['coreModuleBmiBytes']==core_bmi.stat().st_size and work['coreModuleObjectBytes']==core_obj.stat().st_size
        assert selected['components']['core-module']['module']=='cx.core'
        assert selected['components']['core-module']['bmi']==str(core_bmi) and selected['components']['core-module']['obj']==str(core_obj)
        assert selected['components']['core-headers']['path']==str(include_root)
        assert work['coreModuleRecords']==2 and trace_opens('sdk-selected-module',core_bmi)>0 and trace_opens('sdk-selected-module',core_obj)>0
        decoded=read_bmi(core_bmi.read_bytes())
        assert decoded['module']=='cx.core' and decoded['cxxEdition']==23
        assert {row['name'] for row in decoded['exportRecords']}==expected_symbols
        for row in decoded['exportRecords']:
            assert row['symbol']==row['name'] and row['returnType']=='bool' and row['noexcept'] is True
            assert row['parameterTypes']==(['u32'] if row['name']=='cx_core_byte_in_range' else ['i32'])
        sec,sym=read_tables(core_obj.read_bytes())
        for name in expected_symbols:
            assert defined_function(sec,sym,{name})['binding']==1

        header_closures={
            'header_collections': {'cx/core.hpp','cx/core/scalar_numeric.hpp','cx/core/scalar_result.hpp','cx/core/scalar_static_vec.hpp','cx/core/scalar_ring.hpp','cx/core/scalar_matrix.hpp'},
            'header_text': {'cx/core/byte_buffer.hpp','cx/core/byte_text.hpp','cx/core/bounded_utf8.hpp','cx/core/scalar_csv.hpp'},
            'header_regex': {'cx/core/byte_buffer.hpp','cx/core/scalar_regex.hpp','cx/core/regex_match.hpp','cx/core/bounded_regex.hpp'},
        }
        objects=[]
        for name,required in header_closures.items():
            source=fixture/(name+'.cpp')
            obj=root/(name+'.obj')
            deps=root/(name+'.dependency.json')
            label=name+'-compile'
            _,event=invoke(label,[cxc,*flags,'--sdk-component=core-headers',f'--dependency-facts={deps}',
                '-c',source,'-o',obj],0)
            assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
            assert '--strict' not in event['argv'] and not any(arg.startswith('--module-provider=') for arg in event['argv'])
            proof=json.loads(deps.read_text())
            assert proof['schema']=='cxc.native-tu-dependencies.v1' and proof['accepted'] is True and proof['complete'] is True
            selected_paths={Path(row['path']) for row in proof['inputs'] if Path(row['path']).is_relative_to(include_root)}
            assert required<= {str(path.relative_to(include_root)) for path in selected_paths},(name,proof)
            assert all(Path(row['path'])==source or Path(row['path']).is_relative_to(include_root) for row in proof['inputs']),proof
            actual=sorted((str(path.relative_to(include_root)),path.stat().st_size,trace_opens(label,path)) for path in selected_paths)
            assert all(opens>0 for _,_,opens in actual),actual
            assert not trace_opens(label,core_bmi) and not trace_opens(label,core_obj) and not trace_opens(label,optional_other)
            sections,symbols=read_tables(obj.read_bytes())
            assert defined_function(sections,symbols,{name})['binding']==1
            print(label+'_actual_dependencies='+json.dumps({'inputBytes':proof['inputBytes'],'inputIdentities':proof['inputIdentities'],
                'probeAttempts':proof['probeAttempts'],'physicalHeaders':actual,'objectBytes':obj.stat().st_size},sort_keys=True),flush=True)
            objects.append(obj)

        # Two independent ordinary Native importers read the same real
        # installed BMI, not a rebuilt provider source or arbitrary sidecar.
        previous={}
        for name,caller_name in [('module_relay','module_relay'),('module_main','main')]:
            source=fixture/(name+'.cpp')
            obj=root/(name+'.o')
            facts=root/(name+'.import.json')
            label=name+'-compile'
            _,event=invoke(label,[cxc,*flags,f'--module-import=cx.core={core_bmi}',f'--module-import-facts={facts}',
                '-c',source,'-o',obj],0)
            assert event['kind']=='compile' and obj.read_bytes().startswith(b'\x7fELF')
            assert '--strict' not in event['argv'] and not any(arg.startswith('--module-provider=') for arg in event['argv'])
            proof=json.loads(facts.read_text())
            assert proof['schema']=='cxc.native-module-importer.v1' and proof['accepted'] is True
            assert proof['bodySafety']=='unproved' and proof['safety']=='ordinary-native'
            assert proof['validatedBmis'] is True and proof['validatedObject'] is True
            assert proof['importRequests']==16 and proof['modulesLoaded']==1 and proof['moduleReuses']==15
            assert proof['bmiRecordsRead']==proof['typedBindings']==proof['importedFunctions']==2
            assert proof['bmiBytes']==core_bmi.stat().st_size and proof['importedCalls']==32
            assert set(proof['importedSymbols'])==expected_symbols
            assert trace_opens(label,core_bmi)>0 and not trace_opens(label,core_obj) and not trace_opens(label,optional_other)
            sec,sym=read_tables(obj.read_bytes())
            caller=defined_function(sec,sym,{caller_name})
            for symbol in expected_symbols:
                _,rows=call_relocations(sec,sym,caller,symbol,external=True,minimum_calls=16)
                assert len(rows)==16,(name,symbol,len(rows))
            print(label+'_actual_import='+json.dumps({'proof':proof,'bmiOpens':trace_opens(label,core_bmi),
                'objectBytes':obj.stat().st_size,'physicalImportedCalls':32},sort_keys=True),flush=True)
            objects.append(obj)
            previous[obj]=obj.read_bytes()

        app=root/'combined-core-app'
        linkfacts=root/'combined-core-app.link.json'
        _,event=invoke('combined-link',[cxc,*flags,core_obj,*objects,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link' and app.read_bytes().startswith(b'\x7fELF')
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        assert trace_opens('combined-link',core_obj)>0 and not trace_opens('combined-link',core_bmi)
        targets.add(app)
        _,event=invoke('combined-run',[app],42)
        assert event['kind']=='target'
        print('combined_physical='+json.dumps({'providerBytes':core_obj.stat().st_size,
            'objectBytes':{obj.name:obj.stat().st_size for obj in objects},
            'linkObjects':link['objects'],'relocations':link['relocations'],'executableBytes':app.stat().st_size},sort_keys=True),flush=True)

        # A selected typed importer does not prove imported body safety.
        refused=root/'strict-module.o'
        rejected_facts=root/'strict-module.import.json'
        result,event=invoke('strict-module-refusal',[cxc,*flags,'--strict',
            f'--module-import=cx.core={core_bmi}',f'--module-import-facts={rejected_facts}',
            '-c',fixture/'strict_module.cpp','-o',refused],'reject')
        assert event['kind']=='compile' and not refused.exists() and not rejected_facts.exists()
        assert 'cannot prove imported body safety in Strict mode' in (result.stdout+result.stderr).decode(errors='replace')
        result,event=invoke('unsupported-target-refusal',[cxc,'sdk','inspect','--root',sdk,'--target','unsupported-core-test','--json',
                                                   '--component','core-module'],'reject')
        assert event['kind']=='query' and 'unsupported Native SDK target' in (result.stdout+result.stderr).decode(errors='replace')
        assert all(obj.read_bytes()==data for obj,data in previous.items())
        print(f'S34_NATIVE_CORE_PUBLIC_TRACE_PASS invocations={count} headers=3 importers=2 import_requests=32 physical_import_calls=64',flush=True)


if __name__=='__main__':
    main()
