#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual installed Native SDK closure and consumption process trace."""
import argparse
import ast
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

from s17_native_provider_observe import read_bmi
from s11_native_machine_elf import read_tables, defined_function, call_relocations

STRING = r'"(?:[^"\\]|\\.)*"'
EXEC = re.compile(r'(?m)^(\d+\.\d+)\s+execve\((' + STRING + r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT = re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx', type=Path, required=True)
    p.add_argument('--cxc', type=Path, required=True, help='actual raw current Native CXC producer')
    p.add_argument('--installer', type=Path, required=True)
    p.add_argument('--work', type=Path)
    p.add_argument('--receipts', type=Path, required=True)
    p.add_argument('--strace', default='strace')
    args = p.parse_args()
    cx, cxc, installer = [path.resolve(strict=True) for path in (args.cx,args.cxc,args.installer)]
    python = Path(sys.executable).resolve(strict=True)
    receipts = args.receipts.resolve()
    receipts.mkdir(parents=True,exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
    count = 0
    with tempfile.TemporaryDirectory(prefix='s27-sdk-assembly-',dir=args.work) as tmp:
        base = Path(tmp).resolve()
        home = base/'home'
        home.mkdir()
        env = {k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(home),NO_COLOR='1',LC_ALL='C')
        targets = set()
        project = base/'cx-user'

        def write(path, content):
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text(content,encoding='utf-8')
            return path

        def audit(prefix,label):
            events,file_calls,bytes_total = [],Counter(),0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                bytes_total+=trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text),(label,trace.name)
                file_calls.update({name:len(re.findall(r'\b'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64')})
                matches=list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches)==1,(label,trace.name,matches)
                m=matches[0]
                last=EXIT.search(text)
                assert last,(label,trace.name)
                executable=Path(ast.literal_eval(m[2])).resolve()
                argv=[ast.literal_eval(token) for token in re.findall(STRING,m[3])]
                event={'exe':str(executable),'argv':argv,'start':m[1],'end':last[1],
                       'exit':int(last[2]),'pid':trace.name.rsplit('.',1)[-1]}
                assert Decimal(event['end'])>=Decimal(event['start'])
                if executable==python:
                    assert len(argv)>1 and Path(argv[1]).resolve()==installer,argv
                    event['kind']='installer'
                elif executable==cx:
                    event['kind']='cx'
                elif executable==cxc or (executable.is_relative_to(base) and executable.name=='cxc'):
                    if '--linker=cxclinker' in argv:
                        event['kind']='link'
                    elif '-c' in argv:
                        event['kind']='compile'
                    elif '--version' in argv or 'sdk' in argv or 'module' in argv:
                        event['kind']='query'
                    else:
                        raise AssertionError((executable,argv))
                elif executable in targets or (executable.is_relative_to(project) and executable.name=='sdk_app'):
                    event['kind']='target'
                else:
                    raise AssertionError(('unexpected process',executable,argv))
                events.append(event)
            assert events,label
            events.sort(key=lambda e:Decimal(e['start']))
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2),encoding='utf-8')
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' file_calls={json.dumps(dict(file_calls),sort_keys=True)} trace_bytes={bytes_total}',flush=True)
            return events

        def invoke(label,argv,expected=0,extra_env=None):
            nonlocal count
            prefix=receipts/f'{label}.trace'
            call=[args.strace,'-ff','-ttt','-s','8192','-e',
                'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64',
                '-o',str(prefix),*map(str,argv)]
            tick=time.monotonic_ns()
            result=subprocess.run(call,cwd=base,env={**env,**(extra_env or {})},capture_output=True,timeout=180)
            elapsed=time.monotonic_ns()-tick
            count+=1
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':
                assert result.returncode!=0,(argv,result)
                assert not any(e['kind']=='target' for e in events)
            else:
                assert result.returncode==expected,(argv,result.returncode,result.stdout,result.stderr)
            return result,events

        def inventory(root):
            entries={}
            for path in root.rglob('*'):
                assert not path.is_symlink(),path
                if path.is_file():
                    entries[path.relative_to(root).as_posix()]=path.stat().st_size
            return entries


        from s15_native_sdk_layout import HEADERS, INCLUDE, ARCHIVE, MANIFEST, sdk_link_proof
        from s13_native_linker_observe import archive_members
        module_bmi=Path('sysroot/usr/lib/cxc/modules/cx.sdk.bmi')
        module_obj=Path('sysroot/usr/lib/cxc/modules/cx.sdk.obj')
        core_files={'bin/cxc',str(MANIFEST),str(ARCHIVE),*(str(INCLUDE/name) for name in HEADERS)}
        module_files={str(module_bmi),str(module_obj)}

        def component_access(label):
            # Only actual open/stat operations, not the literal appearance
            # of optional paths inside a read manifest or JSON response.
            found=[]
            for trace in sorted(receipts.glob(label+'.trace.*')):
                for line in trace.read_text(errors='replace').splitlines():
                    if re.search(r'\b(?:openat|newfstatat|statx|readlink)\(',line) and (
                        'cx.sdk.bmi' in line or 'cx.sdk.obj' in line):
                        found.append(line)
            return found

        def check_discovery(doc,root,has_modules,requested):
            assert doc['schema']=='cxc.native-sdk-discovery.v1' and doc['scope']=='native-sdk-layout-v1'
            assert doc['assemblyScope']=='native-sdk-components-v1' and doc['accepted'] is True
            assert doc['frontend']=='CXCfronted' and doc['backend']=='native' and doc['target']=='linux-x64'
            assert doc['profile']==('native-modular' if has_modules else 'native-minimal')
            assert doc['installedComponents']==(['core','modules'] if has_modules else ['core'])
            assert doc['selectedComponents']==(['core','modules'] if requested else ['core'])
            assert doc['root']==str(root) and doc['driver']==str(root/'bin/cxc') and doc['driverIdentity']=='same-file'
            assert doc['sysroot']==str(root/'sysroot')
            assert doc['components']['headers']['path']==str(root/INCLUDE) and doc['components']['libraries']['path']==str(root/ARCHIVE)
            work=doc['work']
            assert work['manifestBytes']==(root/MANIFEST).stat().st_size
            assert work['driverBytes']==64 and work['headerFiles']==len(HEADERS)
            assert work['archiveBytes']==(root/ARCHIVE).stat().st_size and work['archiveMembers']==2
            assert work['pathProbes']>0
            if requested:
                mod=doc['components']['modules']
                assert all(mod.get(key)==value for key,value in {'kind':'native-bmi-object','available':True,'module':'cx.sdk','bmi':str(root/module_bmi),
                            'obj':str(root/module_obj),'cxxEdition':23}.items()),mod
                assert mod['exportedFunctions']==2 and mod['bmiBytes']==(root/module_bmi).stat().st_size
                assert mod['objectBytes']==(root/module_obj).stat().st_size
                assert mod['exportRecords']==read_bmi((root/module_bmi).read_bytes())['exportRecords']
                assert work['moduleBmiBytes']==(root/module_bmi).stat().st_size
                assert work['moduleObjectBytes']==(root/module_obj).stat().st_size and work['moduleRecords']==2
            else:
                assert work['moduleBmiBytes']==work['moduleObjectBytes']==work['moduleRecords']==0
                assert 'modules' not in doc['components'] or doc['components']['modules']['available'] is False
            return work

        def install(label,root,modules):
            argv=[python,installer,'--compiler',cxc,'--root',root,'--target','linux-x64','--json']
            if modules:
                argv+=['--component','modules']
            result,events=invoke(label,argv)
            report=json.loads(result.stdout)
            assert report['schema']=='cxc.native-sdk-install.v1' and report['accepted'] is True
            assert report['root']==str(root) and report['driver']==str(root/'bin/cxc')
            assert report['selectedComponents']==(['core','modules'] if modules else ['core'])
            files=inventory(root)
            assert set(files)==(core_files | (module_files if modules else set())),files
            assert report['installedBytes']==sum(files.values())
            assert report['headerFiles']==len(HEADERS) and report['archiveMembers']==2
            assert report['archive']==str(root/ARCHIVE)
            members=archive_members((root/ARCHIVE).read_bytes())
            assert set(members)=={'memory.obj','string.obj'}
            assert all(data.startswith(b'\x7fELF') for data in members.values())
            assert report['runtimeObjectBytes']==sum(map(len,members.values()))
            compiled=[e for e in events if e['kind']=='compile']
            assert len(compiled)==(3 if modules else 2),compiled
            assert all('--backend=native' in e['argv'] and e['exit']==0 for e in compiled)
            assert any(any(arg.endswith('memory.cpp') for arg in e['argv']) for e in compiled)
            assert any(any(arg.endswith('string.cpp') for arg in e['argv']) for e in compiled)
            assert all(e['kind'] not in ('link','target','cx') for e in events)
            if modules:
                assert report['moduleBmiBytes']==files[str(module_bmi)] and report['moduleObjectBytes']==files[str(module_obj)]
                assert report['moduleRecords']==2 and report['moduleCompileElapsedNs']>0
                assert any(any(arg.startswith('--module-provider=cx.sdk') for arg in e['argv']) for e in compiled)
                decoded=read_bmi((root/module_bmi).read_bytes())
                assert decoded['module']=='cx.sdk' and decoded['cxxEdition']==23
                assert {row['name'] for row in decoded['exportRecords']}=={'cx_sdk_min','cx_sdk_max'}
                assert all(row['returnType']=='i32' and row['parameterTypes']==['i32','i32']
                           and row['symbol']==row['name'] and row['noexcept'] is True for row in decoded['exportRecords'])
                sections,symbols=read_tables((root/module_obj).read_bytes())
                assert all(defined_function(sections,symbols,{name})['binding']==1 for name in ('cx_sdk_min','cx_sdk_max'))
            else:
                assert report['moduleCompileElapsedNs']==report['moduleBmiBytes']==report['moduleObjectBytes']==report['moduleRecords']==0
            work=check_discovery(report['discovery'],root,modules,modules)
            print(label+'_physical='+json.dumps({'files':files,'installedBytes':sum(files.values()),
                  'archiveMembers':{n:len(d) for n,d in members.items()},'discoveryWork':work,
                  'moduleCompileElapsedNs':report['moduleCompileElapsedNs']},sort_keys=True),flush=True)
            return files

        minimal=base/'minimal'
        modular=base/'modular'
        minimal_files=install('install-core',minimal,False)
        modular_files=install('install-modules',modular,True)
        assert all(minimal_files[name]==modular_files[name] for name in core_files-{str(MANIFEST)})
        for root,modules,requested,label in [(minimal,False,False,'core-inspect'),
              (modular,True,False,'modular-core-inspect'),(modular,True,True,'modular-selected-inspect')]:
            argv=[root/'bin/cxc','sdk','inspect','--root',root,'--target','linux-x64','--json']
            if requested:
                argv+=['--component','modules']
            result,events=invoke(label,argv)
            assert len(events)==1 and events[0]['kind']=='query'
            work=check_discovery(json.loads(result.stdout),root,modules,requested)
            physical=component_access(label)
            assert bool(physical)==requested,(label,physical)
            print(label+'_actual_selection='+json.dumps({'work':work,'optionalPathOperations':len(physical)},sort_keys=True),flush=True)

        core_source=write(base/'runtime.cpp','#include <cstddef>\n#include <cstring>\n#include <cstdint>\n#include <climits>\n'
            'int main() {\n'
            '    if (sizeof(std::int32_t) != 4 || INT_MAX != 2147483647) return 4;\n'
            "    char source[] = {'a','b','4','2','\\0'}; char destination[6] = {};\n"
            '    void* (*volatile move_bytes)(void*, const void*, std::size_t) = &std::memmove;\n'
            '    int (*volatile compare_bytes)(const char*, const char*) = &std::strcmp;\n'
            '    move_bytes(destination,source,5); if (compare_bytes(destination,source)!=0) return 1;\n'
            '    move_bytes(destination,destination+2,3); if(compare_bytes(destination,"42")!=0) return 2;\n'
            "    return (destination[0]-'0')*10+(destination[1]-'0');\n}\n")
        for root,label in [(minimal,'core-runtime'),(modular,'modular-core-runtime')]:
            driver=root/'bin/cxc'
            flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
                   f'--sysroot={root/"sysroot"}']
            obj=base/(label+'.obj')
            app=base/label
            linkfacts=base/(label+'.json')
            _,events=invoke(label+'-compile',[driver,*flags,'-c',core_source,'-o',obj])
            assert len(events)==1 and events[0]['kind']=='compile' and not component_access(label+'-compile')
            assert obj.read_bytes().startswith(b'\x7fELF')
            _,events=invoke(label+'-link',[driver,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app])
            assert len(events)==1 and events[0]['kind']=='link' and not component_access(label+'-link')
            proof=sdk_link_proof(json.loads(linkfacts.read_text()),root,2)
            assert proof['accepted'] is True and proof['validatedImage'] is True and proof['executableBytes']==app.stat().st_size
            targets.add(app)
            _,events=invoke(label+'-run',[app],42)
            assert len(events)==1 and events[0]['kind']=='target'
            print(label+'_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
                  'archiveMembersSelected':proof['sdkRuntimeMembersSelected'],'archiveMembersDecoded':proof['sdkRuntimeMembersDecoded']},sort_keys=True),flush=True)


        # Genuine installed optional module. This is an ordinary importer,
        # not a transferable Strict body proof. Its BMI and object are
        # supplied by the installer, not rebuilt from the provider source.
        consumer=write(base/'consumer.cpp','import cx.sdk;\nimport cx.sdk;\n'
            'int main() {\n    if (cx_sdk_min(42,90) != 42) return 1;\n'
            '    if (cx_sdk_max(17,42) != 42) return 2;\n    return 42;\n}\n')
        driver=modular/'bin/cxc'
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={modular/"sysroot"}']
        consumer_obj=base/'consumer.o'
        importfacts=base/'import-facts.json'
        _,events=invoke('installed-module-compile',[driver,*flags,
                  f'--module-import=cx.sdk={modular/module_bmi}',f'--module-import-facts={importfacts}',
                  '-c',consumer,'-o',consumer_obj])
        assert len(events)==1 and events[0]['kind']=='compile'
        assert component_access('installed-module-compile')
        report=json.loads(importfacts.read_text())
        assert report['schema']=='cxc.native-module-importer.v1' and report['accepted'] is True
        assert report['bodySafety']=='unproved' and report['safety']=='ordinary-native' and report['validatedBmis'] is True
        assert report['cxxEdition']==23 and report['importRequests']==2 and report['modulesLoaded']==1
        assert report['moduleReuses']==1 and report['bmiRecordsRead']==report['typedBindings']==report['importedFunctions']==2
        assert report['bmiBytes']==(modular/module_bmi).stat().st_size and report['importedCalls']==2
        assert set(report['importedSymbols'])=={'cx_sdk_min','cx_sdk_max'}
        sections,symbols=read_tables(consumer_obj.read_bytes())
        caller=defined_function(sections,symbols,{'main'})
        for name in ('cx_sdk_min','cx_sdk_max'):
            _,rows=call_relocations(sections,symbols,caller,name,external=True,minimum_calls=1)
            assert len(rows)==1
        module_app=base/'module-app'
        linkfacts=base/'module-link.json'
        _,events=invoke('installed-module-link',[driver,*flags,modular/module_obj,consumer_obj,
                  '--linker=cxclinker','--link-facts',linkfacts,'-o',module_app])
        assert len(events)==1 and events[0]['kind']=='link' and component_access('installed-module-link')
        proof=sdk_link_proof(json.loads(linkfacts.read_text()),modular,0)
        assert proof['accepted'] is True and proof['validatedImage'] is True
        assert proof['executableBytes']==module_app.stat().st_size
        targets.add(module_app)
        _,events=invoke('installed-module-run',[module_app],42)
        assert len(events)==1 and events[0]['kind']=='target'
        print('installed_module_physical='+json.dumps({'importedCalls':report['importedCalls'],
                 'bmiRecordsRead':report['bmiRecordsRead'],'bmiBytes':report['bmiBytes'],
                 'providerObjectBytes':(modular/module_obj).stat().st_size,'consumerObjectBytes':consumer_obj.stat().st_size,
                 'executableBytes':module_app.stat().st_size,'runtimeArchiveMembersSelected':proof['sdkRuntimeMembersSelected']},sort_keys=True),flush=True)

        # Real driver/SDK selection through the product's native consumer
        # command. No automatic module insertion into the ordinary app.
        for root,requested,label in [(minimal,False,'cx-core-selection'),(modular,False,'cx-modular-core-selection'),
                                     (modular,True,'cx-modular-selected')]:
            argv=[cx,'toolchain','show','--target','linux-x64','--json']
            if requested:
                argv+=['--component','modules']
            result,events=invoke(label,argv,extra_env={'CX_CXC':str(root/'bin/cxc')})
            report=json.loads(result.stdout)
            actual_selector=check_discovery(report['nativeSdk'],root,root==modular,requested)
            assert report['engine']=='native' and report['frontend']=='CXCfronted'
            print(label+'_actual_selector='+json.dumps(actual_selector,sort_keys=True),flush=True)
            version_query,inspect_query=[e for e in events if e['kind']=='query']
            assert all(Path(e['exe'])==root/'bin/cxc' and e['exit']==0 for e in (version_query,inspect_query))
            assert version_query['argv'][1:]==['--backend=native','--version','--json']
            expected_inspect=['sdk','inspect','--root',str(root),'--target','linux-x64','--json']
            if requested:
                expected_inspect+=['--component','modules']
            assert inspect_query['argv'][1:]==expected_inspect,(inspect_query,expected_inspect)
            assert not any(e['kind'] in ('compile','link','target') for e in events)
            assert bool(component_access(label))==requested

        # Actual independent CX Strict scalar/header consumer defaults to the
        # core closure of the installed modular SDK.
        write(project/'cx.toml','[package]\nname = "sdk_app"\nversion = "0.1.0"\ncpp = 23\n\n'
              '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
              '[native]\nkind = "app"\nmodules = false\nsources = ["main.cpp"]\noutput = "sdk_app"\n')
        write(project/'main.cpp','#include <cstdint>\n#include <climits>\n'
              'int main() { std::int32_t value = 42; return value; }\n')
        result,events=invoke('cx-installed-core-run',[cx,'-C',project,'run','--offline','--json'],42,
                             extra_env={'CX_CXC':str(modular/'bin/cxc')})
        report=json.loads(result.stdout)
        actual=[e for e in events if e['kind']=='compile']
        assert len(actual)==1 and '--strict' in actual[0]['argv']
        assert len([e for e in events if e['kind']=='link'])==1
        assert len([e for e in events if e['kind']=='target' and e['exit']==42])==1
        assert not component_access('cx-installed-core-run')
        native_sdk=report['compiler']['nativeSdk']
        assert native_sdk['selectedComponents']==['core'] and native_sdk['installedComponents']==['core','modules']
        print('cx_installed_core_actual_selection='+json.dumps(native_sdk['work'],sort_keys=True),flush=True)

        # Genuine CX consumer of the installed module with no authored
        # provider and no module recompilation. Strict default rejects it.
        project=base/'cx-module-user'
        write(project/'cx.toml','[package]\nname = "sdk_app"\nversion = "0.1.0"\ncpp = 23\n\n'
              '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
              '[native]\nkind = "app"\nmodules = true\nsdk-component = "modules"\nsources = ["main.cpp"]\noutput = "sdk_app"\n')
        write(project/'main.cpp',consumer.read_text())
        result,events=invoke('cx-installed-module-run',[cx,'-C',project,'run','--mode','ordinary-module','--offline','--json'],42,
                             extra_env={'CX_CXC':str(modular/'bin/cxc')})
        report=json.loads(result.stdout)
        actual=[e for e in events if e['kind']=='compile']
        assert len(actual)==1 and '--strict' not in actual[0]['argv']
        assert any(arg==f'--module-import=cx.sdk={modular/module_bmi}' for arg in actual[0]['argv'])
        assert not any(any(arg.startswith('--module-provider=') for arg in e['argv']) for e in actual)
        link,=[e for e in events if e['kind']=='link']
        assert str(modular/module_obj) in link['argv']
        assert len([e for e in events if e['kind']=='target' and e['exit']==42])==1
        imported=report['nativeModuleImport']
        selected=report['nativeSdkModule']
        assert selected['module']=='cx.sdk' and selected['bmi']==str(modular/module_bmi) and selected['obj']==str(modular/module_obj)
        assert imported['bodySafety']=='unproved' and imported['importedCalls']==2 and imported['typedBindings']==2
        assert report['compiler']['nativeSdk']['selectedComponents']==['core','modules']
        print('cx_installed_module_actual_selection='+json.dumps({'module':selected,'importRequests':imported['importRequests'],
               'importedCalls':imported['importedCalls'],'typedBindings':imported['typedBindings']},sort_keys=True),flush=True)
        result,events=invoke('cx-module-strict-refusal',[cx,'-C',project,'run','--offline','--json'],'reject',
                             extra_env={'CX_CXC':str(modular/'bin/cxc')})
        assert not any(e['kind'] in ('compile','link','target') for e in events)

        # No replace of an existing valid SDK root; all bytes remain intact
        # and the installer cannot publish a partial or unrelated closure.
        for label,root,options,reason in [
            ('unsupported-target',base/'unsupported',['--target','unsupported-test-target'],'unsupported Native SDK target'),
            ('unknown-component',base/'unknown',['--target','linux-x64','--component','unknown-test-component'],'component'),
            ('existing-root',modular,['--target','linux-x64','--component','modules'],'already exists')]:
            result,events=invoke(label,[python,installer,'--compiler',cxc,'--root',root,*options,'--json'],'reject')
            assert reason in result.stderr.decode(errors='replace'),(label,result)
            assert all(e['kind']=='installer' for e in events),events
            if root!=modular:
                assert not root.exists()
        assert inventory(modular)==modular_files and inventory(minimal)==minimal_files
        print(f'S27_NATIVE_SDK_ASSEMBLY_TRACE_PASS invocations={count} core_files={len(minimal_files)} modular_files={len(modular_files)}',flush=True)


if __name__=='__main__':
    main()

