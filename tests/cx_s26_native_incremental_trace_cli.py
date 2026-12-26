#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real per-TU Native incremental compilation and link process trace."""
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

STRING = r'"(?:[^"\\]|\\.)*"'
EXEC = re.compile(r'(?m)^(\d+\.\d+)\s+execve\((' + STRING + r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT = re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cx', type=Path, required=True)
    p.add_argument('--cxc', type=Path, required=True)
    p.add_argument('--work', type=Path)
    p.add_argument('--receipts', type=Path, required=True)
    p.add_argument('--strace', default='strace')
    args = p.parse_args()
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    receipts = args.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    count = 0
    with tempfile.TemporaryDirectory(prefix='s26-tu-increment-', dir=args.work) as tmp:
        base = Path(tmp).resolve()
        root = base / 'workspace'
        root.mkdir()
        home = base / 'home'
        home.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(home), CX_CXC=str(cxc), NO_COLOR='1', LC_ALL='C')
        lib = [f'lib/unit{i:02}.cpp' for i in range(4)]
        app = [f'app/unit{i:02}.cpp' for i in range(3)] + ['app/main.cpp']
        all_sources = {*lib, *app}
        shared_sources = {lib[0],lib[1],app[0],app[1]}

        def write(path, content):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding='utf-8')
            return path

        def replace_same_stat(path, old, new):
            before = path.stat()
            source = path.read_bytes()
            assert len(old) == len(new) and source.count(old) == 1
            path.write_bytes(source.replace(old, new))
            os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
            after = path.stat()
            assert after.st_size == before.st_size and after.st_mtime_ns == before.st_mtime_ns
            assert path.read_bytes() != source

        write(root / 'cx.toml', '[workspace]\ndefault = "app"\n\n[workspace.members]\nlib = "lib"\napp = "app"\nunused = "unused"\n')
        for name, sources, is_app in [('lib',lib,False),('app',app,True),('unused',['unused/unused.cpp'],False)]:
            text = (f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 26\n\n'
                    '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
                    f'[native]\nkind = "{"app" if is_app else "static"}"\nmodules = false\n'
                    + ('output = "app"\n' if is_app else '')
                    + 'sources = [' + ', '.join(json.dumps(s) for s in sources) + ']\n')
            if is_app:
                text += '\n[dependencies]\nlib = "workspace"\n'
            write(root / name / 'cx.toml', text)
        write(root / 'unused/unused.cpp', 'int ignored() { return must_not_compile; }\n')
        shared = write(root / 'headers/shared.hpp', '#define SHARED_VALUE 4\n')
        irrelevant = write(root / 'headers/irrelevant.hpp', '#define IRRELEVANT_VALUE 1\n')
        names = {source: ('l' if source.startswith('lib/') else 'a') + Path(source).stem for source in [*lib, *app[:-1]]}
        for path, symbol in names.items():
            prefix = '#include "../headers/shared.hpp"\n' if path in shared_sources else ''
            value = 'SHARED_VALUE' if path in shared_sources else '4'
            write(root / path, prefix + f'extern "C" int {symbol}() noexcept {{ return {value}; }}\n')
        # Actual missing-candidate dependence: only this source performs the
        # optional include probe; the new file later changes its semantics.
        write(root / lib[3], '#if __has_include("../headers/optional.hpp")\n'
              '#include "../headers/optional.hpp"\n#else\n#define OPTIONAL_VALUE 4\n#endif\n'
              'extern "C" int lunit03() noexcept { return OPTIONAL_VALUE; }\n')
        write(root / app[-1], ''.join(f'extern "C" int {symbol}() noexcept;\n' for symbol in names.values())
              + 'int main() { return ' + ' + '.join(f'{symbol}()' for symbol in names.values()) + ' + 14; }\n')

        def resolve(file):
            path = Path(file)
            return (path if path.is_absolute() else root / path).resolve()

        def flag(argv, name):
            for i, v in enumerate(argv):
                if v == name and i + 1 < len(argv):
                    return resolve(argv[i + 1])
                if v.startswith(name + '='):
                    return resolve(v.split('=', 1)[1])
            raise AssertionError((name, argv))

        def audit(prefix, label):
            events, file_calls, bytes_total = [], Counter(), 0
            for trace in sorted(receipts.glob(prefix.name + '.*')):
                text = trace.read_text(errors='replace')
                bytes_total += trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b', text), (label, trace.name)
                file_calls.update({name: len(re.findall(r'\b' + name + r'\(', text))
                                   for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64')})
                matches = list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches) == 1, (label, trace.name)
                m = matches[0]
                last = EXIT.search(text)
                assert last, (label, trace.name)
                executable = resolve(ast.literal_eval(m[2]))
                argv = [ast.literal_eval(token) for token in re.findall(STRING, m[3])]
                event = {'exe': str(executable), 'argv': argv, 'start': m[1], 'end': last[1],
                         'exit': int(last[2]), 'pid': trace.name.rsplit('.',1)[-1]}
                assert Decimal(event['end']) >= Decimal(event['start'])
                if executable == cx:
                    event['kind'] = 'cx'
                elif executable == cxc:
                    if '--linker=cxclinker' in argv:
                        event.update(kind='link',output=str(flag(argv,'-o')),
                                     inputs=[str(resolve(v)) for v in argv if v.endswith(('.o','.obj'))])
                    elif any(v.startswith('--module-batch=') for v in argv):
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv and '-c' in argv
                        event['kind'] = 'batch'
                    elif '-c' in argv:
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv, argv
                        candidates = [resolve(v) for v in argv if v.endswith(('.cpp','.cppm'))]
                        if candidates and candidates[0].suffix == '.cpp':
                            assert '--strict' not in argv, 'explicit ordinary does not claim Strict proof'
                        assert len(candidates) == 1 and candidates[0].is_relative_to(root)
                        relative = candidates[0].relative_to(root).as_posix()
                        assert relative in all_sources
                        event.update(kind='compile',source=relative,output=str(flag(argv,'-o')))
                    else:
                        assert '--version' in argv or 'sdk' in argv, argv
                        event['kind'] = 'query'
                else:
                    assert executable.is_relative_to(root) and executable.name == 'app', (executable, argv)
                    event['kind'] = 'target'
                events.append(event)
            assert sum(e['kind'] == 'cx' for e in events) == 1, events
            events.sort(key=lambda e: Decimal(e['start']))
            (receipts / f'{label}.events.json').write_text(json.dumps(events, indent=2), encoding='utf-8')
            print(label + '_actual_process_counts=' + json.dumps(dict(Counter(e['kind'] for e in events)), sort_keys=True)
                  + f' file_calls={json.dumps(dict(file_calls), sort_keys=True)} trace_bytes={bytes_total}', flush=True)
            return events

        def invoke(label, expected, ordinary=True, mode='ordinary-native'):
            nonlocal count
            prefix = receipts / f'{label}.trace'
            cmd = [str(cx), '-C', str(root), 'run', '--offline', '-p','app','-j2','--json']
            if ordinary:
                cmd += ['--mode',mode]
            call = [args.strace, '-ff','-ttt','-s','8192','-e',
                    'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64',
                    '-o',str(prefix),*cmd]
            tick = time.monotonic_ns()
            result = subprocess.run(call, cwd=base, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - tick
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            events = audit(prefix,label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}', flush=True)
            if expected == 'reject':
                assert result.returncode != 0, (cmd,result.stdout,result.stderr)
                assert not any(e['kind'] in ('link','target') for e in events)
            else:
                assert result.returncode == expected, (cmd,result.returncode,result.stdout,result.stderr)
            return json.loads(result.stdout), events


        def successful(label, expected_exit, expected_sources, linked):
            doc, events = invoke(label, expected_exit)
            expected_sources = set(expected_sources)
            compiles = [e for e in events if e['kind'] == 'compile']
            links = [e for e in events if e['kind'] == 'link']
            targets = [e for e in events if e['kind'] == 'target']
            assert {e['source'] for e in compiles} == expected_sources and len(compiles) == len(expected_sources)
            assert all(e['exit'] == 0 for e in compiles) and len(links) == int(linked)
            assert len(targets) == 1 and targets[0]['exit'] == expected_exit
            assert doc['nativePackageMode'] == 'ordinary-native'
            inc = doc['incremental']
            assert inc['schema'] == 'cx-native-incremental/1' and inc['scope'] == 'ordinary-native'
            assert inc['compilerActions'] == inc['compiledUnits'] == len(expected_sources)
            assert inc['reusedUnits'] == len(all_sources)-len(expected_sources)
            assert inc['linkActions'] == int(linked) and inc['reusedLink'] == (not linked) and inc['batchActions'] == 0
            assert inc['receiptSaved'] is True
            print(label + '_actual_incremental=' + json.dumps(inc,sort_keys=True),flush=True)
            assert doc['build']['compiled'] == len(expected_sources) and doc['build']['cached'] == len(all_sources)-len(expected_sources), doc['build']
            exe = resolve(doc['outputs']['app'])
            assert Path(targets[0]['exe']) == exe and exe.read_bytes()[:4] == b'\x7fELF'
            units = {resolve(row['source']).relative_to(root).as_posix(): row for row in doc['units']}
            assert set(units) == all_sources and len(doc['units']) == len(all_sources)
            assert {name for name,row in units.items() if row['state']=='compiled'} == expected_sources
            assert {name for name,row in units.items() if row['state']=='reused'} == all_sources-expected_sources
            objects = {name: resolve(row['object']) for name,row in units.items()}
            assert len(set(objects.values())) == len(all_sources)
            assert all(path.is_file() and path.read_bytes()[:4] == b'\x7fELF' for path in objects.values())
            assert all(row['objectBytes'] == objects[name].stat().st_size for name,row in units.items())
            dep_work = Counter()
            for name,row in units.items():
                deps = row['dependencyFacts']
                assert deps['schema']=='cxc.native-tu-dependencies.v1' and deps['scope']=='native-tu-dependencies-v1'
                assert deps['accepted'] is True and deps['complete'] is True and deps['cacheable'] is True
                assert resolve(deps['source']) == root/name and deps['cxxEdition']==26
                assert json.loads(resolve(row['dependencyReport']).read_text())==deps
                assert deps['volatileTime'] is False and deps['resourceEmbed'] is False
                for key in ('probeAttempts','inputBytes','inputIdentities'):
                    assert type(deps[key]) is int and deps[key]>=0
                    if name in expected_sources:
                        dep_work[key]+=deps[key]
                files = {resolve(record['path']) for record in deps['inputs']}
                assert root/name in files
                assert ((shared in files) == (name in shared_sources))
                assert irrelevant not in files
                prior_optional = root/'headers/optional.hpp'
                probes = [probe for probe in deps['includeProbes'] if resolve(probe['path'])==prior_optional]
                if name == lib[3]:
                    assert probes and any(probe['opened'] == prior_optional.exists() for probe in probes)
                    assert (prior_optional in files) == prior_optional.exists()
                else:
                    assert not probes and prior_optional not in files
            print(label+'_actual_new_dependency_work='+json.dumps(dict(dep_work),sort_keys=True),flush=True)
            proof = doc['build']['linkDetails']['app']
            assert proof['status']==('linked' if linked else 'reused')
            assert proof['nativeLink']['proof']['accepted'] is True and proof['nativeLink']['proof']['validatedImage'] is True
            assert {resolve(path) for values in doc['packageObjects'].values() for path in values} == set(objects.values())
            if links:
                link, = links
                assert link['exit'] == 0
                assert all(Decimal(e['end']) <= Decimal(link['start']) for e in compiles)
                assert Decimal(link['end']) <= Decimal(targets[0]['start'])
                assert Counter(Path(path).name for path in link['inputs']) == Counter(path.name for path in objects.values())
            physical = {'actualCompiled':len(compiles),'actualLinked':len(links),'actualTarget':len(targets),
                        'objectBytes':sum(path.stat().st_size for path in objects.values()), 'executableBytes':exe.stat().st_size}
            print(label + '_physical=' + json.dumps(physical,sort_keys=True), flush=True)
            return doc, exe, objects

        cold_doc, cold_exe, cold_objects = successful('cold',42,all_sources,True)
        unchanged_doc, unchanged_exe, unchanged_objects = successful('no-change',42,(),False)
        assert cold_exe == unchanged_exe and cold_objects == unchanged_objects
        assert cold_exe.read_bytes() == unchanged_exe.read_bytes()
        assert all(cold_objects[name].read_bytes() == unchanged_objects[name].read_bytes() for name in all_sources)
        replace_same_stat(irrelevant,b'VALUE 1',b'VALUE 2')
        unrelated_doc, unrelated_exe, unrelated_objects = successful('unrelated-header',42,(),False)
        assert unrelated_exe == unchanged_exe and unrelated_objects == unchanged_objects
        same_source = root / lib[2]
        replace_same_stat(same_source,b'return 4;',b'return 5;')
        one_doc, one_exe, one_objects = successful('same-stat-source',43,{lib[2]},True)
        assert one_objects[lib[2]] != unrelated_objects[lib[2]] and one_exe != unrelated_exe
        assert one_objects[lib[2]].read_bytes() != unrelated_objects[lib[2]].read_bytes()
        assert all(one_objects[name] == unrelated_objects[name] for name in all_sources-{lib[2]})
        replace_same_stat(shared,b'VALUE 4',b'VALUE 5')
        shared_doc, shared_exe, shared_objects = successful('same-stat-shared-header',47,shared_sources,True)
        assert all(shared_objects[name].read_bytes() != one_objects[name].read_bytes() for name in shared_sources)
        assert all(shared_objects[name] == one_objects[name] for name in all_sources-shared_sources)
        optional = write(root / 'headers/optional.hpp', '#define OPTIONAL_VALUE 5\n')
        probe_doc, probe_exe, probe_objects = successful('newly-present-header',48,{lib[3]},True)
        assert probe_objects[lib[3]] != shared_objects[lib[3]]
        assert all(probe_objects[name] == shared_objects[name] for name in all_sources-{lib[3]})
        snapshot = {file:file.read_bytes() for file in [probe_exe,*probe_objects.values()]}
        bad_path = root / app[2]
        good_source = bad_path.read_bytes()
        bad_path.write_text('extern "C" int aunit02() noexcept { return absent_changed_name; }\n', encoding='utf-8')
        rejected, events = invoke('failed-source', 'reject')
        assert {e['source'] for e in events if e['kind'] == 'compile'} == {app[2]}
        assert any(e['kind'] == 'compile' and e['exit'] != 0 for e in events)
        raw = (receipts/'failed-source.stdout').read_text() + (receipts/'failed-source.stderr').read_text()
        assert 'undeclared name' in raw and 'app/unit02.cpp' in raw, raw
        assert all(file.read_bytes() == value for file,value in snapshot.items())
        # Restore a changed valid value (not the old failing artifact or old
        # cached source). Only this previously failing translation unit may
        # build; all others must remain reusable.
        bad_path.write_bytes(good_source.replace(b'return 4;',b'return 5;'))
        recovered_doc, recovered_exe, recovered_objects = successful('recovered-source',49,{app[2]},True)
        assert all(recovered_objects[name] == probe_objects[name] for name in all_sources-{app[2]})
        recovered_snapshot = {file:file.read_bytes() for file in [recovered_exe,*recovered_objects.values()]}
        negative, events = invoke('default-strict-refusal','reject',ordinary=False)
        assert not any(e['kind'] == 'compile' for e in events)
        assert all(file.read_bytes() == value for file,value in recovered_snapshot.items())
        final_doc, final_exe, final_objects = successful('final-no-change',49,(),False)
        assert final_exe == recovered_exe and final_objects == recovered_objects

        # Separate real module closure: compare actual provider/consumer
        # work with the independent source-only fixture above. A public
        # declaration change does not need to edit the ordinary app source.
        root = base / 'module-workspace'
        root.mkdir()
        providers = ['alpha','beta']
        module_sources = {name:f'{name}/interface.cppm' for name in providers}
        importer = 'app/main.cpp'
        all_sources = {*module_sources.values(),importer}
        write(root / 'cx.toml','[workspace]\ndefault = "app"\n\n[workspace.members]\nalpha = "alpha"\nbeta = "beta"\napp = "app"\n')
        for name in providers:
            source = module_sources[name]
            write(root / name / 'cx.toml',f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 26\nexports = ["trace_{name}"]\n\n'
                  '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
                  f'[native]\nkind = "static"\nmodules = true\nsources = ["{source}"]\n\n'
                  f'[native.module-interfaces]\n"{source}" = "PUBLIC"\n')
            value = 17 if name=='alpha' else 25
            write(root / source,f'export module trace_{name};\nstatic int private_{name}() noexcept {{ return {value}; }}\n'
                  f'export extern "C" int get_{name}() noexcept {{ return private_{name}(); }}\n')
        write(root / 'app/cx.toml','[package]\nname = "app"\nversion = "0.1.0"\ncpp = 26\n\n'
              '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
              '[native]\nkind = "app"\nmodules = true\nsources = ["app/main.cpp"]\noutput = "app"\n\n'
              '[dependencies]\nalpha = "workspace"\nbeta = "workspace"\n')
        importer_file = write(root / importer,'import trace_alpha;\nimport trace_beta;\nint main() { return get_alpha() + get_beta(); }\n')
        original_importer = importer_file.read_bytes()

        def module_success(label, expected_exit, expected_compiled, batch_actions, link_actions):
            doc, events = invoke(label,expected_exit,mode='ordinary-module')
            inc = doc['incremental']
            assert inc['schema'] == 'cx-native-incremental/1' and inc['scope'] == 'ordinary-module'
            assert inc['batchActions'] == batch_actions and inc['linkActions'] == link_actions
            assert inc['reusedLink'] == (link_actions==0) and inc['receiptSaved'] is True
            expected_compiled = set(expected_compiled)
            assert inc['compiledUnits'] == len(expected_compiled) and inc['reusedUnits'] == len(all_sources)-len(expected_compiled)
            assert doc['build']['compiled'] == len(expected_compiled) and doc['build']['cached'] == len(all_sources)-len(expected_compiled)
            batch_events = [e for e in events if e['kind']=='batch']
            compile_events = [e for e in events if e['kind']=='compile']
            links = [e for e in events if e['kind']=='link']
            target, = [e for e in events if e['kind']=='target']
            assert len(batch_events)==batch_actions and len(links)==link_actions
            assert all(e['exit']==0 for e in batch_events+compile_events+links)
            assert inc['compilerActions'] == len(batch_events)+len(compile_events)
            assert target['exit']==expected_exit
            if not batch_actions:
                assert Counter(e['source'] for e in compile_events) == Counter(expected_compiled)
            outputs = doc['outputs']
            exe = resolve(outputs['app'])
            objects = {module_sources[name]:resolve(outputs['providerObjects']['trace_'+name]) for name in providers}
            objects[importer] = resolve(outputs['importerObject'])
            bmis = {name:resolve(outputs['providerBmis']['trace_'+name]) for name in providers}
            units = {resolve(row['source']).relative_to(root).as_posix():row for row in doc['units']}
            assert set(units)==all_sources
            assert {name for name,row in units.items() if row['state']=='compiled'}==expected_compiled
            assert {name for name,row in units.items() if row['state']=='reused'}==all_sources-expected_compiled
            assert all(path.read_bytes()[:4]==b'\x7fELF' for path in [exe,*objects.values()])
            assert Path(target['exe'])==exe and all(path.is_file() for path in bmis.values())
            facts = {row['module']:row for row in doc['nativeModuleProviders']}
            assert set(facts)=={'trace_alpha','trace_beta'}
            assert all(facts['trace_'+name]['accepted'] is True and facts['trace_'+name]['validatedBmi'] is True for name in providers)
            assert doc['nativeModuleImport']['bodySafety']=='unproved' and doc['nativeModuleImport']['safety']=='ordinary-native'
            proof=doc['build']['linkDetails']['app']
            assert proof['status']==('linked' if link_actions else 'reused')
            assert proof['nativeLink']['proof']['accepted'] is True and proof['nativeLink']['proof']['validatedImage'] is True
            print(label+'_actual_incremental='+json.dumps(inc,sort_keys=True),flush=True)
            print(label+'_physical='+json.dumps({'objectBytes':sum(path.stat().st_size for path in objects.values()),
                  'bmiBytes':sum(path.stat().st_size for path in bmis.values()),'executableBytes':exe.stat().st_size,
                  'actualCompilerActions':len(batch_events)+len(compile_events),'actualLinks':len(links)},sort_keys=True),flush=True)
            return exe,objects,bmis,facts

        m0,o0,b0,f0=module_success('module-cold',42,all_sources,1,1)
        m1,o1,b1,f1=module_success('module-no-change',42,(),0,0)
        assert (m1,o1,b1)==(m0,o0,b0)
        alpha = root/module_sources['alpha']
        replace_same_stat(alpha,b'return 17;',b'return 18;')
        m2,o2,b2,f2=module_success('module-private-body',43,{module_sources['alpha']},0,1)
        assert o2[importer]==o1[importer] and o2[module_sources['beta']]==o1[module_sources['beta']]
        assert o2[module_sources['alpha']]!=o1[module_sources['alpha']] and m2!=m1
        # Compare actual public semantic fields; source positions and
        # private body contents are not interchangeable import identities.
        def public_projection(record):
            return [{key:row[key] for key in ('name','symbol','returnType','parameterTypes','linkage','attachment','noexcept')}
                    for row in record['exportRecords']]
        assert public_projection(f2['trace_alpha'])==public_projection(f1['trace_alpha'])
        alpha.write_bytes(alpha.read_bytes()+b'export extern "C" int extra_alpha() noexcept { return 1; }\n')
        m3,o3,b3,f3=module_success('module-public-interface',43,{module_sources['alpha'],importer},0,1)
        assert o3[importer]!=o2[importer] and o3[module_sources['alpha']]!=o2[module_sources['alpha']]
        assert o3[module_sources['beta']]==o2[module_sources['beta']] and b3['beta']==b2['beta']
        assert len(public_projection(f3['trace_alpha']))==len(public_projection(f2['trace_alpha']))+1
        assert importer_file.read_bytes()==original_importer
        m4,o4,b4,f4=module_success('module-final-no-change',43,(),0,0)
        assert (m4,o4,b4)==(m3,o3,b3)
        print(f'S26_NATIVE_INCREMENTAL_TRACE_PASS invocations={count} selected_source_tus=8 shared_header_tus=4 module_providers=2 module_consumers=1',flush=True)


if __name__ == '__main__':
    main()
