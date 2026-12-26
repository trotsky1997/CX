#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real selected CPS installation/update and Native offline consumer."""
import argparse
import ast
import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from collections import Counter
from decimal import Decimal
from pathlib import Path

from s13_native_linker_observe import archive_members
from s11_native_machine_elf import read_tables, defined_function, call_relocations

STRING=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+STRING+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx',type=Path,required=True)
    p.add_argument('--cxc',type=Path,required=True,help='actual installed S27 Native SDK driver')
    p.add_argument('--installer',type=Path,required=True,help='actual existing CXC archive packer source')
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cx,cxc,installer=[path.resolve(strict=True) for path in (args.cx,args.cxc,args.installer)]
    sdk=cxc.parent.parent
    # Reuse the shipped deterministic GNU index writer on real Native ELF
    # object bytes; no foreign compiler/archiver and no placeholder members.
    # Import only the explicit task-authorized product helper.
    sys.dont_write_bytecode=True
    spec=importlib.util.spec_from_file_location('cxc_sdk_archive_packer',installer)
    packer=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(packer)
    receipts=args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count=0
    with tempfile.TemporaryDirectory(prefix='s29-cps-material-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        home=root/'home'
        home.mkdir()
        project=root/'consumer'
        source_prefix=root/'source-package'
        installed=root/'installed-package'
        env={k:v for k,v in os.environ.items() if not (k.startswith('CX_') or k.startswith('CPS_'))}
        env.update(HOME=str(home),CX_CXC=str(cxc),NO_COLOR='1',LC_ALL='C')
        producer_flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
                        f'--sysroot={sdk/"sysroot"}']
        headers=['api.hpp',*(f'value{i}.hpp' for i in range(1,8))]
        descriptor_rel=Path('lib/cps/TracePack/TracePack.cps')
        archive_rel=Path('lib/libtrace.a')
        header_rel=[Path('include/trace')/name for name in headers]
        receipt_rel=Path('.cx-cps-install.json')
        material={str(archive_rel),*map(str,header_rel)}
        expected_paths={*material,str(descriptor_rel),str(receipt_rel)}

        def write(path,content):
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text(content,encoding='utf-8')
            return path

        def trace_audit(prefix,label):
            events,file_calls,bytes_total=[],Counter(),0
            optional_attempts=[]
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                bytes_total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
                file_calls.update({name:len(re.findall(r'\b'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','rename','renameat','renameat2','link','linkat','unlink','unlinkat','write')})
                for line in text.splitlines():
                    if re.search(r'\b(?:openat|newfstatat|statx|readlink)\(',line):
                        if 'unused-option-' in line or 'include/unused-option' in line:
                            optional_attempts.append(line)
                matches=list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name)
                m=matches[0];last=EXIT.search(text)
                assert last,(label,trace.name)
                exe=Path(ast.literal_eval(m[2])).resolve()
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                event={'exe':str(exe),'argv':argv,'start':m[1],'end':last[1],'exit':int(last[2]),
                       'pid':trace.name.rsplit('.',1)[-1]}
                assert Decimal(event['end'])>=Decimal(event['start'])
                if exe==cx:
                    event['kind']='cx'
                elif exe==cxc:
                    if '--linker=cxclinker' in argv:
                        event['kind']='link'
                    elif '-c' in argv:
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv
                        event['kind']='compile'
                    else:
                        assert '--version' in argv or 'sdk' in argv,argv
                        event['kind']='query'
                else:
                    assert exe.is_relative_to(project) and exe.name=='consumer', (exe,argv)
                    event['kind']='target'
                events.append(event)
            assert events and not optional_attempts,(label,optional_attempts)
            events.sort(key=lambda e:Decimal(e['start']))
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                +f' file_calls={json.dumps(dict(file_calls),sort_keys=True)} trace_bytes={bytes_total} optional_payload_ops={len(optional_attempts)}',flush=True)
            return events

        def invoke(label,argv,expected=0):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            call=[args.strace,'-ff','-ttt','-s','8192','-e',
                'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,rename,renameat,renameat2,link,linkat,unlink,unlinkat,write',
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=root,env=env,capture_output=True,timeout=180)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=trace_audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0,(argv,result.stdout,result.stderr)
                assert not any(e['kind']=='target' for e in events)
            else:
                assert result.returncode==expected,(argv,result.returncode,result.stdout,result.stderr)
            return result,events

        for i in range(1,8):
            write(source_prefix/'include/trace'/f'value{i}.hpp',f'#pragma once\n#define TRACE_VALUE_{i} {i}\n')
        write(source_prefix/'include/trace/api.hpp','#pragma once\n'+''.join(f'#include "value{i}.hpp"\n' for i in range(1,8))
            +'extern "C" int trace_core() noexcept;\nextern "C" int trace_helper() noexcept;\n')
        for i in range(8):
            write(source_prefix/'include/unused-option'/f'unused-option-{i}.hpp',f'#pragma once\n#define UNUSED_{i} {i}\n')
        descriptor={'cps_version':'0.15','name':'TracePack','version':'1.0.0','compat_version':'1.0.0',
            'cps_path':'@prefix@/lib/cps/TracePack','platform':{'isa':'x86_64','kernel':'linux'},
            'default_components':['api'],'configurations':['Release'],
            'components':{
                'api':{'type':'interface','requires':[':archive'],
                       'includes':['@prefix@/include/trace'],
                       'file_sets':[{'type':'includes','root':'@prefix@/include/trace','files':headers}]},
                'archive':{'type':'archive','location':'@prefix@/lib/libtrace.a'},
                'unused':{'type':'interface','includes':['@prefix@/include/unused-option'],
                          'file_sets':[{'type':'includes','root':'@prefix@/include/unused-option',
                                        'files':[f'unused-option-{i}.hpp' for i in range(8)]}]}}}
        descriptor_file=write(source_prefix/descriptor_rel,json.dumps(descriptor,indent=2)+'\n')
        core_source=write(root/'producer/core.cpp','extern "C" int trace_core() noexcept { return 17; }\n')
        helper_source=write(root/'producer/helper.cpp','extern "C" int trace_helper() noexcept { return 25; }\n')
        core_obj=root/'producer/core.obj'
        helper_obj=root/'producer/helper.obj'
        archive=source_prefix/archive_rel
        archive.parent.mkdir(parents=True,exist_ok=True)

        def produce(label,src,obj,symbol):
            _,events=invoke(label,[cxc,*producer_flags,'-c',src,'-o',obj])
            assert len(events)==1 and events[0]['kind']=='compile'
            sections,symbols=read_tables(obj.read_bytes())
            assert defined_function(sections,symbols,{symbol})['binding']==1
        produce('provider-core',core_source,core_obj,'trace_core')
        produce('provider-helper',helper_source,helper_obj,'trace_helper')
        def pack():
            started=time.monotonic_ns()
            archive.write_bytes(packer.archive_bytes([('core.obj',core_obj.read_bytes()),('helper.obj',helper_obj.read_bytes())]))
            members=archive_members(archive.read_bytes())
            assert set(members)=={'core.obj','helper.obj'}
            assert members['core.obj']==core_obj.read_bytes() and members['helper.obj']==helper_obj.read_bytes()
            print('actual_pack='+json.dumps({'archiveBytes':archive.stat().st_size,'members':{k:len(v) for k,v in members.items()},
                  'elapsedNs':time.monotonic_ns()-started},sort_keys=True),flush=True)
        pack()

        def inventory(prefix):
            files={}
            if prefix.exists():
                for path in prefix.rglob('*'):
                    assert not path.is_symlink(),path
                    if path.is_file():
                        files[path.relative_to(prefix).as_posix()]=path.read_bytes()
            return files

        def install(label,status,expected_copied,expected_reused):
            result,events=invoke(label,[cx,'interop','cps','install','--from',descriptor_file,
                '--prefix',installed,'--component','api','--configuration','Release','--target','linux-x64','--json'])
            assert len(events)==1 and events[0]['kind']=='cx'
            doc=json.loads(result.stdout)
            assert doc['format']=='cx-native-cps-install/1' and doc['materialScope']=='native-cps-installed-v1'
            assert doc['target']=='linux-x64' and doc['package']=='TracePack' and doc['version']=='1.0.0'
            assert doc['descriptor']==str(descriptor_rel) and doc['prefix']==str(installed) and doc['status']==status
            assert {row['component'] for row in doc['selected']}=={'api','archive'}
            assert all(row['configuration']=='Release' for row in doc['selected'])
            files=inventory(installed)
            assert set(files)==expected_paths,files.keys()
            disk_receipt=json.loads(files[str(receipt_rel)])
            for field in ('format','materialScope','target','package','version','descriptor','selected','files'):
                assert disk_receipt[field]==doc[field],field
            assert {row['path'] for row in doc['files']}==expected_paths-{str(receipt_rel)}
            for row in doc['files']:
                assert row['bytes']==len(files[row['path']])
                assert row['kind']==('descriptor' if row['path']==str(descriptor_rel) else 'archive' if row['path']==str(archive_rel) else 'header')
            projected=json.loads(files[str(descriptor_rel)])
            assert projected['name']=='TracePack' and projected['cps_path']==descriptor['cps_path']
            assert set(projected['components'])=={'api','archive'}
            assert all(files[name]==(source_prefix/name).read_bytes() for name in material)
            work=doc['work']
            assert work['materialFiles']==len(material) and work['materialBytes']==sum(len(files[name]) for name in material)
            assert work['copiedFiles']==expected_copied and work['reusedFiles']==expected_reused
            assert work['publicationCount']==(0 if status=='unchanged' else 1)
            if status=='installed':
                assert work['copiedBytes']==work['materialBytes']
            elif status=='unchanged':
                assert work['copiedBytes']==0
                assert work['comparedFiles']==len(material) and work['comparedBytes']>=work['materialBytes']
            else:
                assert work['copiedBytes']==len(files[str(archive_rel)]) and work['comparedFiles']==len(material)
            print(label+'_actual_install_work='+json.dumps(work,sort_keys=True),flush=True)
            print(label+'_physical='+json.dumps({'files':{k:len(v) for k,v in files.items()},'bytes':sum(map(len,files.values()))},sort_keys=True),flush=True)
            return files

        initial=install('cold-install','installed',9,0)
        original_header_ids={str(name):((installed/name).stat().st_dev,(installed/name).stat().st_ino) for name in header_rel}
        unchanged=install('unchanged-install','unchanged',0,9)
        assert unchanged==initial


        # Independent local consumer uses the actual managed installed CPS
        # leaf. All eight selected headers are reached by one real include
        # and both archive members contribute to the executed result.
        project.mkdir()
        write(project/'cx.toml','[package]\nname = "consumer"\nversion = "1.0.0"\ncpp = 23\n\n'
            '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
            '[dependencies]\nchoice = {cps = "TracePack", descriptor = "../installed-package/lib/cps/TracePack/TracePack.cps", components = ["api"], configuration = "Release"}\n\n'
            '[native]\nkind = "app"\nmodules = false\nsources = ["main.cpp"]\noutput = "consumer"\n')
        main_source=write(project/'main.cpp','#include "api.hpp"\nint main() {\n'
            '    if ('+' + '.join(f'TRACE_VALUE_{i}' for i in range(1,8))+' != 28) return 9;\n'
            '    return trace_core()+trace_helper();\n}\n')

        def consumer(label,value,expected_compile,expected_link):
            result,events=invoke(label,[cx,'-C',project,'run','--mode','ordinary-native','--offline','--json'],value)
            doc=json.loads(result.stdout)
            compiles=[e for e in events if e['kind']=='compile']
            links=[e for e in events if e['kind']=='link']
            target,=[e for e in events if e['kind']=='target']
            assert target['exit']==value and len(links)==expected_link
            if expected_compile is None:
                assert len(compiles) in (0,1)
            else:
                assert len(compiles)==expected_compile
            assert doc['nativePackageMode']=='ordinary-native'
            evidence,=doc['nativeCps']
            assert evidence['scope']=='native-cps-installed-v1' and evidence['package']=='TracePack'
            assert evidence['prefix']==str(installed) and evidence['version']=='1.0.0'
            assert evidence['bodySafety']=='unproved'
            assert set(evidence['includeDirectories'])=={str(installed/'include/trace')}
            assert set(evidence['archives'])=={str(installed/archive_rel)}
            assert set(evidence['headers'])=={str(installed/name) for name in header_rel}
            assert {row['path'] for row in evidence['files']}==expected_paths-{str(receipt_rel)}
            assert all('--strict' not in e['argv'] for e in compiles)
            if compiles:
                assert len(compiles)==1 and str(main_source) in compiles[0]['argv']
                assert str(installed/'include/trace') in compiles[0]['argv'] or ('-I'+str(installed/'include/trace')) in compiles[0]['argv']
            if links:
                assert len(links)==1 and str(installed/archive_rel) in links[0]['argv']
            assert not any(e['kind']=='compile' and (str(core_source) in e['argv'] or str(helper_source) in e['argv']) for e in events)
            proof=doc['build']['linkDetails']['consumer']['nativeLink']['proof']
            assert proof['accepted'] is True and proof['validatedInputs'] is True and proof['validatedImage'] is True
            assert proof['linker']=='cxclinker' and proof['sdkRuntimeMembersSelected']==0
            assert proof['archiveMembersSelected']==2 and proof['archiveMembersDecoded']>=2
            exe=Path(doc['outputs']['consumer']).resolve()
            assert exe==Path(target['exe']) and exe.read_bytes().startswith(b'\x7fELF')
            assert proof['executableBytes']==exe.stat().st_size
            units=[row for row in doc['units'] if Path(row['source']).resolve()==main_source]
            assert len(units)==1
            obj=Path(units[0]['object']).resolve()
            sections,symbols=read_tables(obj.read_bytes())
            caller=defined_function(sections,symbols,{'main'})
            for symbol in ('trace_core','trace_helper'):
                _,rows=call_relocations(sections,symbols,caller,symbol,external=True,minimum_calls=1)
                assert len(rows)==1
            print(label+'_physical='+json.dumps({'actualCompiled':len(compiles),'actualLinked':len(links),
                'consumerObjectBytes':obj.stat().st_size,'executableBytes':exe.stat().st_size,
                'archiveInputs':proof['archiveInputs'],'archiveMembersDecoded':proof['archiveMembersDecoded'],
                'archiveMembersSelected':proof['archiveMembersSelected'],'sdkRuntimeMembersSelected':proof['sdkRuntimeMembersSelected']},sort_keys=True),flush=True)
            return exe,obj

        old_app,old_obj=consumer('offline-consumer',42,1,1)
        old_app_bytes=old_app.read_bytes()
        old_obj_bytes=old_obj.read_bytes()
        result,events=invoke('strict-default-refusal',[cx,'-C',project,'run','--offline','--json'],'reject')
        assert not any(e['kind'] in ('compile','link','target') for e in events)
        assert old_app.read_bytes()==old_app_bytes and old_obj.read_bytes()==old_obj_bytes
        # Rejection occurs against an actual selected missing source.
        # The complete previously published generation must remain intact.
        missing=source_prefix/header_rel[-1]
        missing_bytes=missing.read_bytes()
        missing.unlink()
        result,events=invoke('failed-selected-install',[cx,'interop','cps','install','--from',descriptor_file,
                '--prefix',installed,'--component','api','--configuration','Release','--target','linux-x64','--json'],'reject')
        assert len(events)==1 and events[0]['kind']=='cx'
        assert inventory(installed)==initial
        missing.write_bytes(missing_bytes)
        recovered=install('restored-unchanged-install','unchanged',0,9)
        assert recovered==initial
        # Same-size/same-mtime source edit produces a new genuine native
        # core object. The selected archive is the only material changed.
        st=core_source.stat()
        core_source.write_bytes(core_source.read_bytes().replace(b'return 17;',b'return 18;'))
        os.utime(core_source,ns=(st.st_atime_ns,st.st_mtime_ns))
        assert core_source.stat().st_size==st.st_size and core_source.stat().st_mtime_ns==st.st_mtime_ns
        produce('changed-provider-core',core_source,core_obj,'trace_core')
        pack()
        updated=install('changed-archive-install','updated',1,8)
        assert updated[str(archive_rel)]!=initial[str(archive_rel)]
        assert all(updated[name]==initial[name] for name in map(str,header_rel))
        assert updated[str(descriptor_rel)]==initial[str(descriptor_rel)]
        assert all(((installed/name).stat().st_dev,(installed/name).stat().st_ino)==original_header_ids[str(name)] for name in header_rel)
        changed_app,changed_obj=consumer('changed-offline-consumer',43,None,1)
        assert changed_app!=old_app
        assert old_app.read_bytes()==old_app_bytes
        final=install('final-unchanged-install','unchanged',0,9)
        assert final==updated
        consumer('final-offline-reuse',43,0,0)
        print(f'S29_NATIVE_CPS_MATERIAL_TRACE_PASS invocations={count} selected_headers={len(headers)} native_archive_members=2 unselected_headers=8',flush=True)


if __name__=='__main__':
    main()

