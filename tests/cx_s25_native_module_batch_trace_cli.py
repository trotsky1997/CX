#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent physical Native module batch, real compiler process and rollback."""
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
from s01_native_first_dogfood_cli import safety_report, policy_ok
from s11_native_machine_elf import read_tables, defined_function, call_relocations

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

    with tempfile.TemporaryDirectory(prefix='s25-module-batch-', dir=args.work) as tmp:
        base = Path(tmp).resolve()
        root = base / 'workspace'
        root.mkdir()
        home = base / 'home'
        home.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(home), CX_CXC=str(cxc), NO_COLOR='1', LC_ALL='C')
        providers = [f'provider{i:02}' for i in range(8)]
        names = {name: f'trace_{name}' for name in providers}
        exported = {name: [f'{name}_call_{i:02}' for i in range(32)] for name in providers}
        all_symbols = {symbol for values in exported.values() for symbol in values}
        repeat_imports = 8

        def write(path, content):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding='utf-8')
            return path

        def package(name, text, deps=(), app=False):
            unit = 'main.cpp' if app else 'interface.cppm'
            manifest = (f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 26\n'
                        + ('' if app else f'exports = ["{names[name]}"]\n')
                        + '\n[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
                        + f'[native]\nkind = "{"app" if app else "static"}"\nmodules = true\n'
                        + ('output = "app"\n' if app else '')
                        + f'sources = ["{name}/{unit}"]\n')
            if not app:
                manifest += f'\n[native.module-interfaces]\n"{name}/{unit}" = "PUBLIC"\n'
            if deps:
                manifest += '\n[dependencies]\n' + ''.join(f'{dep} = "workspace"\n' for dep in deps)
            write(root / name / 'cx.toml', manifest)
            return write(root / name / unit, text)

        names['unused'] = 'trace_unused'
        write(root / 'cx.toml', '[workspace]\ndefault = "app"\n\n[workspace.members]\n' +
              ''.join(f'{name} = "{name}"\n' for name in [*providers, 'app', 'unused']))
        for name in providers:
            definitions = [f'export module {names[name]};',
                           f'static int {name}_private(int value) noexcept {{ return value; }}']
            for index, symbol in enumerate(exported[name]):
                body = f'{name}_private(value)' if index == 0 else 'value'
                definitions.append(f'export extern "C" int {symbol}(int value) noexcept {{ return {body}; }}')
            package(name, '\n'.join(definitions) + '\n')
        package('unused', 'export module trace_unused;\nexport extern "C" int unused_bad() noexcept { return undeclared_unused; }\n')
        imports = ''.join(f'import {names[name]};\n' for _ in range(repeat_imports) for name in providers)
        body = ['int main() {', '    int total = 0;']
        body.extend(f'    total += {symbol}(1);' for name in providers for symbol in exported[name])
        body.extend([f'    return total == {len(all_symbols)} ? 42 : 9;', '}'])
        source = package('app', imports + '\n'.join(body) + '\n', providers, app=True)
        original = source.read_bytes()

        def resolve(path):
            file = Path(path)
            return (file if file.is_absolute() else root / file).resolve()

        def audit(prefix, label, cx_count=1):
            found, file_calls, bytes_total = [], Counter(), 0
            traces = sorted(receipts.glob(prefix.name + '.*'))
            assert traces, label
            for trace in traces:
                text = trace.read_text(errors='replace')
                bytes_total += trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b', text), (label, trace)
                file_calls.update({name: len(re.findall(r'\b' + name + r'\(', text))
                                   for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64')})
                matches = list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches) == 1, (label, trace.name, matches)
                m = matches[0]
                last = EXIT.search(text)
                assert last, (label, trace.name)
                executable = resolve(ast.literal_eval(m[2]))
                argv = [ast.literal_eval(token) for token in re.findall(STRING, m[3])]
                event = {'exe': str(executable), 'argv': argv, 'start': m[1], 'end': last[1],
                         'exit': int(last[2]), 'pid': trace.name.rsplit('.', 1)[-1]}
                assert Decimal(event['end']) >= Decimal(event['start']), event
                if executable == cx:
                    event['kind'] = 'cx'
                elif executable == cxc:
                    if '--linker=cxclinker' in argv:
                        event['kind'] = 'link'
                    elif '--version' in argv or 'sdk' in argv:
                        event['kind'] = 'query'
                    else:
                        event['kind'] = 'compile'
                else:
                    assert executable.is_relative_to(root) and executable.name == 'app', (executable, argv)
                    event['kind'] = 'target'
                found.append(event)
            assert sum(e['kind'] == 'cx' for e in found) == cx_count, found
            found.sort(key=lambda e: Decimal(e['start']))
            (receipts / f'{label}.events.json').write_text(json.dumps(found, indent=2), encoding='utf-8')
            print(label + '_actual_process_counts=' + json.dumps(dict(Counter(e['kind'] for e in found)), sort_keys=True)
                  + f' file_calls={json.dumps(dict(file_calls), sort_keys=True)} trace_bytes={bytes_total}', flush=True)
            return found

        def invoke(label, mode, expected):
            nonlocal count
            prefix = receipts / f'{label}.trace'
            cmd = [str(cx), '-C', str(root), 'run', '--offline', '-p', 'app', '-j2', '--json']
            if mode:
                cmd += ['--mode', mode]
            call = [args.strace, '-ff', '-ttt', '-s', '8192', '-e',
                    'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64',
                    '-o', str(prefix), *cmd]
            tick = time.monotonic_ns()
            result = subprocess.run(call, cwd=base, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - tick
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            events = audit(prefix, label)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}', flush=True)
            if expected == 'reject':
                assert result.returncode != 0, (cmd, result.stdout, result.stderr)
            else:
                assert result.returncode == expected, (cmd, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout), events


        def fact_identity(pf, name, obj, bmi):
            raw = bmi.read_bytes()
            decoded = read_bmi(raw)
            assert decoded['module'] == names[name] and decoded['cxxEdition'] == 26
            assert decoded['typedDeclarations'] == 33 and decoded['privateFunctions'] == 1
            assert decoded['exportedFunctions'] == len(exported[name])
            assert {record['name'] for record in decoded['exportRecords']} == set(exported[name])
            assert all(record['name'] == record['symbol'] and record['parameterTypes'] == ['i32']
                       and record['returnType'] == 'i32' and record['noexcept'] is True
                       and record['linkage'] == 'C' and record['attachment'] == 'global-module'
                       and record['line'] >= 3 and record['column'] > 0 for record in decoded['exportRecords'])
            assert all(resolve(record['file']) == root / name / 'interface.cppm' for record in decoded['exportRecords'])
            assert pf['accepted'] is True and pf['validatedBmi'] is True and pf['validatedObject'] is True
            assert pf['schema'] == 'cxc.native-module-provider.v1' and pf['module'] == names[name]
            assert pf['exportRecords'] == decoded['exportRecords'] and pf['bmiBytes'] == len(raw)
            assert pf['objectBytes'] == obj.stat().st_size
            assert pf['bmiWriteRecords'] == len(exported[name]) and pf['bmiReadRecords'] == len(exported[name])
            sections, symbols = read_tables(obj.read_bytes())
            for symbol in exported[name]:
                assert defined_function(sections, symbols, {symbol})['binding'] == 1
            private = [s for rows in symbols.values() for s in rows if name + '_private' in s['name']]
            assert all(s['binding'] == 0 for s in private)
            return len(raw)

        def imported_identity(pf, obj, selected, requests, calls):
            selected_symbols = {symbol for name in selected for symbol in exported[name]}
            assert pf['schema'] == 'cxc.native-module-importer.v1' and pf['scope'] == 'native-module-importer-v1'
            assert pf['accepted'] is True and pf['validatedBmis'] is True and pf['validatedObject'] is True
            assert pf['safety'] == 'ordinary-native' and pf['bodySafety'] == 'unproved'
            assert pf['target'] == 'linux-x64' and pf['cxxEdition'] == 26
            assert pf['importRequests'] == requests and pf['modulesLoaded'] == len(selected)
            assert pf['moduleReuses'] == requests - len(selected)
            assert pf['objectBytes'] == obj.stat().st_size
            assert pf['bmiRecordsRead'] == pf['bmiReads'] == pf['bmiBytesRead'] == 0
            assert pf['bmiRecordsBound'] == pf['typedBindings'] == pf['importedFunctions'] == len(selected_symbols)
            assert pf['batchBmiReuses'] == len(selected)
            assert pf['importedCalls'] == len(calls)
            assert set(pf['importedSymbols']) == set(calls)
            assert {row['name'] for row in pf['modules']} == {names[name] for name in selected}
            sections, symbols = read_tables(obj.read_bytes())
            matches = {sym['name']: sym for rows in symbols.values() for sym in rows
                       if sym['name'] in set(calls)}
            assert set(matches) == set(calls) and all(sym['section'] == 0 and sym['binding'] == 1 and sym['type'] == 0
                                                     for sym in matches.values())
            caller = defined_function(sections, symbols, {'main'} if 'main' in {s['name'] for rows in symbols.values() for s in rows} else {'relay'})
            # The observed genuine PC-relative relocations occupy E8 displacement
            # fields with signed -4 addends in the real emitted caller.
            count_calls = 0
            for symbol in calls:
                _, rows = call_relocations(sections, symbols, caller, symbol, external=True, minimum_calls=1)
                assert len(rows) == 1
                count_calls += len(rows)
            return count_calls

        def success(doc, events, label):
            data = doc.get('data', doc)
            batch = data['nativeModuleBatch']
            assert batch['schema'] == 'cxc.native-module-batch.v1' and batch['scope'] == 'native-module-batch-v1'
            assert batch['accepted'] is True and batch['safety'] == 'ordinary-native' and batch['bodySafety'] == 'unproved'
            assert data['moduleImportMode'] == 'ordinary-native'
            assert data['build']['compiled'] == len(providers)+1 and data['build']['cached'] == 0
            graph = data['packageActionGraph']
            assert graph['status'] == 'resolved' and graph['roots'] == ['product/app']
            assert {row['id'] for row in graph['actions']} == {'product/app', *('product/'+name for name in providers)}
            order = graph['order']
            assert all(order.index('product/'+name) < order.index('product/app') for name in providers)
            assert {(row['from'], row['to'], row['role']) for row in graph['edges']} == {('product/app','product/'+name,'dependency') for name in providers}
            assert batch['providerUnits'] == len(providers) and batch['importerUnits'] == 1
            assert batch['unitsCompiled'] == len(providers) + 1
            assert batch['bmiWrites'] == batch['bmiReads'] == len(providers)
            assert batch['bmiWriteRecords'] == batch['bmiReadRecords'] == len(all_symbols)
            assert batch['bmiReuses'] == len(providers)
            assert batch['validatedObjects'] is True and batch['validatedBmis'] is True
            assert len(batch['units']) == len(providers) + 1
            assert [row['kind'] for row in batch['units']] == ['provider'] * len(providers) + ['importer']
            assert batch['importRequests'] == len(providers)*repeat_imports
            assert batch['moduleReuses'] == len(providers)*(repeat_imports-1)
            assert batch['typedBindings'] == batch['importedCalls'] == len(all_symbols)
            outputs = data['outputs']
            request = resolve(outputs['request'])
            batch_facts = resolve(outputs['batchFacts'])
            assert batch_facts.is_file() and json.loads(batch_facts.read_text()) == batch
            request_rows = request.read_text().splitlines()
            assert request_rows[0] == 'cxc-native-module-batch/1' and len(request_rows) == len(providers)+2
            assert all(row.startswith('provider\t') for row in request_rows[1:-1]) and request_rows[-1].startswith('importer\t')
            pf_by_module = {row['module']: row for row in data['nativeModuleProviders']}
            assert set(pf_by_module) == set(names[name] for name in providers)
            assert set(outputs['providerObjects']) == set(outputs['providerBmis']) == set(pf_by_module)
            app = resolve(outputs['app'])
            importer = resolve(outputs['importerObject'])
            objects, bmis = {}, {}
            for name in providers:
                module = names[name]
                objects[name] = resolve(outputs['providerObjects'][module])
                bmis[name] = resolve(outputs['providerBmis'][module])
                assert objects[name].is_file() and bmis[name].is_file()
                fact_identity(pf_by_module[module], name, objects[name], bmis[name])
                unit, = [u for u in data['units'] if u.get('module') == module]
                assert unit['kind'] == 'provider' and resolve(unit['object']) == objects[name] and resolve(unit['bmi']) == bmis[name]
                assert json.loads(resolve(unit['facts']).read_text()) == pf_by_module[module]
                policy, summary, diagnostics = safety_report(resolve(unit['safetyReport']))
                assert policy_ok(policy, summary) and not diagnostics and summary['objectBytes'] == objects[name].stat().st_size
            expected_bytes = sum(path.stat().st_size for path in bmis.values())
            assert batch['bmiBytesWritten'] == batch['bmiBytesRead'] == expected_bytes
            assert batch['objectBytes'] == importer.stat().st_size + sum(path.stat().st_size for path in objects.values())
            ip = data['nativeModuleImport']
            unit = data['units'][-1]
            assert unit['kind'] == 'importer' and unit['mode'] == 'ordinary-native' and 'nativeSafety' not in unit
            assert json.loads(resolve(unit['facts']).read_text()) == ip
            assert ip['bmiBytes'] == expected_bytes
            assert imported_identity(ip, importer, providers, len(providers)*repeat_imports, all_symbols) == len(all_symbols)
            assert len({*objects.values(), *bmis.values(), importer, app}) == 2*len(providers)+2
            compiles = [e for e in events if e['kind'] == 'compile']
            links = [e for e in events if e['kind'] == 'link']
            targets = [e for e in events if e['kind'] == 'target']
            compile_event, = compiles
            link, = links
            target, = targets
            assert any(arg.startswith('--module-batch=') for arg in compile_event['argv']) and '-c' in compile_event['argv']
            assert '--backend=native' in compile_event['argv'] and '--compile-device=cpu' in compile_event['argv']
            assert '--strict' not in compile_event['argv'] and compile_event['exit'] == 0
            assert link['exit'] == 0 and target['exit'] == 42 and Path(target['exe']) == app
            assert Decimal(compile_event['end']) <= Decimal(link['start']) <= Decimal(link['end']) <= Decimal(target['start'])
            link_inputs = [Path(arg).name for arg in link['argv'] if arg.endswith(('.o','.obj'))]
            assert Counter(link_inputs) == Counter(path.name for path in [*objects.values(), importer])
            assert app.read_bytes()[:4] == b'\x7fELF'
            proof = data['build']['linkDetails']['app']['nativeLink']['proof']
            assert proof['linker'] == 'cxclinker' and proof['accepted'] is True and proof['validatedImage'] is True
            assert proof['validatedInputs'] is True and proof['executableBytes'] == app.stat().st_size
            print(label + '_actual_batch=' + json.dumps({key: value for key, value in batch.items() if key != 'units'}, sort_keys=True), flush=True)
            print(label + '_physical=' + json.dumps({'bmiBytes': expected_bytes, 'providerObjectBytes': sum(p.stat().st_size for p in objects.values()),
                  'importerObjectBytes': importer.stat().st_size, 'executableBytes': app.stat().st_size,
                  'externalCallRelocations': len(all_symbols), 'linkObjects': proof['objects'], 'linkRelocations': proof['relocations']}, sort_keys=True), flush=True)
            return app, [*objects.values(), *bmis.values(), importer, request, batch_facts, *(resolve(u['facts']) for u in data['units']), *(resolve(u['safetyReport']) for u in data['units'] if u['kind'] == 'provider')]

        doc, events = invoke('valid-batch-run', 'ordinary-module', 42)
        app, artifacts = success(doc, events, 'valid_batch')
        previous = {file: file.read_bytes() for file in (app, *artifacts)}
        parent = app.parent.parent
        prior_generations = {path.name for path in parent.iterdir()}

        def reject(label, mode, reason):
            rejected, events = invoke(label, mode, 'reject')
            assert not any(e['kind'] in ('link','target') for e in events)
            raw = (receipts / (label + '.stdout')).read_text() + (receipts / (label + '.stderr')).read_text()
            assert reason in raw, (label, reason, raw)
            assert all(path.read_bytes() == data for path, data in previous.items())
            assert {path.name for path in parent.iterdir()} == prior_generations
            print(label + '_actual_refusal=' + json.dumps(rejected.get('diagnostics', rejected.get('error', rejected)), sort_keys=True), flush=True)

        reject('default-strict-refusal', None, 'Native module batch requires explicit ordinary-module --offline')
        source.write_bytes(original.replace(b'provider00_call_00(1)', b'provider00_private(1)', 1))
        reject('private-export-refusal', 'ordinary-module', 'undeclared function name')
        source.write_bytes(original.replace(b'import trace_provider00;', b'import trace_unknown;', 1))
        reject('unknown-module-refusal', 'ordinary-module', 'trace_unknown')
        source.write_bytes(original)
        prior_provider = root / providers[0] / 'interface.cppm'
        provider_source = prior_provider.read_bytes()
        prior_provider.write_bytes(provider_source.replace(b'export module trace_provider00;', b'export module different_trace;', 1))
        reject('provider-identity-refusal', 'ordinary-module', 'provider00/interface.cppm:1:1: native module provider name or primary interface does not match')
        prior_provider.write_bytes(provider_source)
        manifests = [root / name / 'cx.toml' for name in providers[:2]]
        old_manifests = [file.read_bytes() for file in manifests]
        for i, file in enumerate(manifests):
            file.write_bytes(old_manifests[i] + f'\n[dependencies]\n{providers[1-i]} = "workspace"\n'.encode())
        reject('dependency-cycle-refusal', 'ordinary-module', 'cycle')
        for file, content in zip(manifests, old_manifests):
            file.write_bytes(content)
        doc, events = invoke('restored-batch-run', 'ordinary-module', 42)
        restored, _ = success(doc, events, 'restored_batch')
        assert restored != app and all(path.read_bytes() == data for path, data in previous.items())
        assert len({path.name for path in parent.iterdir()} - prior_generations) == 1
        print(f'S25_NATIVE_MODULE_BATCH_CX_PASS invocations={count} providers={len(providers)} exports={len(all_symbols)} import_requests={len(providers)*repeat_imports}', flush=True)


        # The CX path has exactly one app TU. The direct public driver
        # separately exercises two consumer TUs sharing actual decoded BMIs.
        # No old artifact or batch read-back is supplied to this invocation.
        direct = root / 'direct'
        direct.mkdir()
        selected = providers[:2]
        shared_symbols = [symbol for name in selected for symbol in exported[name]]
        prefix_imports = ''.join(f'import {names[name]};\n' for _ in range(2) for name in selected)
        relay = write(direct / 'relay.cpp', prefix_imports + 'extern "C" int relay() noexcept {\n'
                      + '    int total = 0;\n' + ''.join(f'    total += {symbol}(1);\n' for symbol in shared_symbols)
                      + '    return total;\n}\n')
        entry = write(direct / 'main.cpp', prefix_imports + 'extern "C" int relay() noexcept;\nint main() {\n'
                      + '    int total = 0;\n' + ''.join(f'    total += {symbol}(1);\n' for symbol in shared_symbols)
                      + f'    return (total == {len(shared_symbols)} && relay() == {len(shared_symbols)}) ? 42 : 7;\n}}\n')

        def direct_step(label, argv, expected):
            nonlocal count
            prefix = receipts / f'{label}.trace'
            call = [args.strace, '-ff', '-ttt', '-s', '8192', '-e',
                    'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64',
                    '-o', str(prefix), *map(str, argv)]
            tick = time.monotonic_ns()
            result = subprocess.run(call, cwd=root, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - tick
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            events = audit(prefix, label, cx_count=0)
            assert len(events) == 1, events
            assert result.returncode == expected if expected != 'reject' else result.returncode != 0, (argv, result)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}', flush=True)
            return result

        objects = [direct / f'{name}.o' for name in selected]
        bmis = [direct / f'{name}.bmi' for name in selected]
        provider_facts = [direct / f'{name}.json' for name in selected]
        relay_object, entry_object = direct / 'relay.o', direct / 'main.o'
        relay_facts, entry_facts = direct / 'relay.json', direct / 'main.json'
        rows = []
        for i, name in enumerate(selected):
            rows.append(['provider', names[name], root / name / 'interface.cppm', objects[i], bmis[i],
                         provider_facts[i], direct / f'{name}.safety.jsonl'])
        for path, obj, facts in ((relay, relay_object, relay_facts), (entry, entry_object, entry_facts)):
            rows.append(['importer', path, obj, facts, ','.join(names[name] for name in selected)])
        # The real batch orders providers before dependent consumers even
        # when a consumer appears before the providers in its input request.
        rows = [rows[2], rows[0], rows[1], rows[3]]
        batch_path = write(direct / 'batch.tsv', 'cxc-native-module-batch/1\n' +
                           ''.join('\t'.join(map(str, row)) + '\n' for row in rows))
        facts_path = direct / 'batch.json'
        sdk = cxc.parent.parent / 'sysroot'
        flags = ['--backend=native', '--target=linux', '--compile-device=cpu', '-std=c++26',
                 f'--sysroot={sdk}']
        direct_step('direct-shared-bmi-batch', [cxc, *flags, '-c', f'--module-batch={batch_path}',
                    f'--module-batch-facts={facts_path}'], 0)
        batch = json.loads(facts_path.read_text())
        assert batch['accepted'] is True and batch['validatedBmis'] is True and batch['validatedObjects'] is True
        assert batch['providerUnits'] == 2 and batch['importerUnits'] == 2 and batch['unitsCompiled'] == 4
        assert batch['bmiWrites'] == batch['bmiReads'] == 2
        assert batch['bmiWriteRecords'] == batch['bmiReadRecords'] == len(shared_symbols)
        assert batch['bmiReuses'] == 4 and batch['importRequests'] == 8 and batch['moduleReuses'] == 4
        assert batch['typedBindings'] == batch['importedCalls'] == len(shared_symbols)*2
        assert batch['bmiBytesWritten'] == batch['bmiBytesRead'] == sum(file.stat().st_size for file in bmis)
        assert batch['objectBytes'] == sum(file.stat().st_size for file in [*objects, relay_object, entry_object])
        assert [row['kind'] for row in batch['units']] == ['provider','provider','importer','importer']
        assert [row['bmiReuses'] for row in batch['units'][2:]] == [2,2]
        for i, name in enumerate(selected):
            fact_identity(json.loads(provider_facts[i].read_text()), name, objects[i], bmis[i])
        for obj, facts in ((relay_object, relay_facts), (entry_object, entry_facts)):
            imported_identity(json.loads(facts.read_text()), obj, selected, 4, shared_symbols)
        print('direct_actual_multi_consumer=' + json.dumps({k:v for k,v in batch.items() if k != 'units'}, sort_keys=True), flush=True)
        direct_app = direct / 'app'
        direct_step('direct-internal-link', [cxc, *flags, '--linker=cxclinker', *objects, relay_object,
                    entry_object, '-o', direct_app], 0)
        assert direct_app.read_bytes()[:4] == b'\x7fELF'
        direct_step('direct-real-execution', [direct_app], 42)
        # An unknown provider mapping must not compile or publish any outputs.
        # Reuse only fresh path names, never prior product paths.
        denied = direct / 'unknown-provider'
        denied.mkdir()
        row1 = ['importer', entry, denied / 'main.o', denied / 'main.json',
                names[selected[0]] + ',trace_absent']
        row2 = ['provider', names[selected[0]], root / selected[0] / 'interface.cppm',
                denied / 'provider.o', denied / 'provider.bmi', denied / 'provider.json', denied / 'safety.jsonl']
        row3 = ['provider', names[selected[1]], root / selected[1] / 'interface.cppm',
                denied / 'provider1.o', denied / 'provider1.bmi', denied / 'provider1.json', denied / 'safety1.jsonl']
        bad_tsv = write(denied / 'bad.tsv', 'cxc-native-module-batch/1\n' +
                        ''.join('\t'.join(map(str, row)) + '\n' for row in (row1,row2,row3)))
        bad_result = direct_step('direct-unknown-provider-refusal', [cxc, *flags, '-c', f'--module-batch={bad_tsv}',
                    f'--module-batch-facts={denied / "batch.json"}'], 'reject')
        assert not any(p != bad_tsv for p in denied.iterdir())
        assert b'unknown native module batch provider trace_absent' in bad_result.stderr, bad_result.stderr
        print(f'S25_NATIVE_MODULE_BATCH_TRACE_PASS invocations={count} cx_providers={len(providers)} cx_exports={len(all_symbols)} direct_consumers=2 direct_provider_reads=2 direct_reuses=4', flush=True)


if __name__ == '__main__':
    main()

