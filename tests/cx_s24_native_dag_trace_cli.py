#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real Native package DAG scheduling, child overlap and rollback."""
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
FORBIDDEN = re.compile(r'(?:^|-)(?:cc1plus|cc1|gcc|g\+\+|clang(?:\+\+)?|cc|collect2|ld(?:\.lld)?)(?:$|[-0-9])')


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
    with tempfile.TemporaryDirectory(prefix='s24-native-dag-', dir=args.work) as tmp:
        base = Path(tmp).resolve()
        root = base / 'workspace'
        root.mkdir()
        home = base / 'home'
        home.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(home), CX_CXC=str(cxc), NO_COLOR='1', LC_ALL='C')
        leaves = [f'leaf{i:02}' for i in range(6)]
        mids = [f'mid{i:02}' for i in range(4)]
        pairs = [(0, 1), (1, 2), (3, 4), (4, 5)]
        products = {**{name: [] for name in leaves},
                    **{name: [leaves[a], leaves[b]] for name, (a, b) in zip(mids, pairs)},
                    'app': mids}
        needs = {'product/' + name: {'product/' + dep for dep in deps} for name, deps in products.items()}
        needs['link/app'] = {'product/app'}
        jobs = 2

        def write(path, content):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding='utf-8')
            return path

        all_members = [*products, 'unselected']
        write(root / 'cx.toml', '[workspace]\ndefault = "app"\n\n[workspace.members]\n' +
              ''.join(f'{name} = "{name}"\n' for name in all_members))

        def package(name, text, deps=(), kind='static'):
            unit = f'{name}_unit.cpp'
            manifest = (f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 26\n\n'
                        '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n'
                        f'[native]\nkind = "{kind}"\nmodules = false\n'
                        + (f'output = "{name}"\n' if kind == 'app' else '')
                        + f'sources = ["{name}/{unit}"]\n')
            if deps:
                manifest += '\n[dependencies]\n' + ''.join(f'{dep} = "workspace"\n' for dep in deps)
            write(root / name / 'cx.toml', manifest)
            return write(root / name / unit, text)

        # Genuine compute/compile load, not delay injection. The actual leaf
        # exported scalar function invokes every payload function and verifies
        # their defined unsigned arithmetic on the executed valid path.
        payload_count = 128
        for index, name in enumerate(leaves, 1):
            definitions = []
            calls = []
            for i in range(payload_count):
                symbol = f'{name}_op_{i:03}'
                definitions.append(f'extern "C" unsigned int {symbol}(unsigned int x) noexcept {{ return (x + {i + 1}u) ^ {i + 1}u; }}')
                calls.append(f'    total += {symbol}(0u);')
            definitions += [f'extern "C" int {name}_value() noexcept {{', '    unsigned int total = 0u;',
                            *calls, f'    return total == 0u ? {index} : 99;', '}']
            package(name, '\n'.join(definitions) + '\n')
        for name, (a, b) in zip(mids, pairs):
            first, second = leaves[a], leaves[b]
            text = (f'extern "C" int {first}_value() noexcept;\n'
                    f'extern "C" int {second}_value() noexcept;\n'
                    f'extern "C" int {name}_value() noexcept {{ return {first}_value() + {second}_value(); }}\n')
            package(name, text, (first, second))
        app_text = ''.join(f'extern "C" int {name}_value() noexcept;\n' for name in mids)
        app_text += 'int main() { return ' + ' + '.join(name + '_value()' for name in mids) + ' + 14; }\n'
        package('app', app_text, mids, kind='app')
        package('unselected', 'int this_must_not_compile() { return missing_unselected_name; }\n')
        bad_leaf = root / leaves[0] / f'{leaves[0]}_unit.cpp'
        original = bad_leaf.read_bytes()

        def resolve(path):
            file = Path(path)
            return (file if file.is_absolute() else root / file).resolve()

        def flag(argv, name):
            for i, v in enumerate(argv):
                if v == name and i + 1 < len(argv):
                    return resolve(argv[i + 1])
                if v.startswith(name + '='):
                    return resolve(v.split('=', 1)[1])
            raise AssertionError((name, argv))

        def read_trace(traces, label):
            found, file_calls, bytes_total = [], Counter(), 0
            for trace in traces:
                text = trace.read_text(errors='replace')
                bytes_total += trace.stat().st_size
                assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b', text), (label, text)
                file_calls.update({name: len(re.findall(r'\b' + name + r'\(', text))
                                   for name in ('connect', 'openat', 'newfstatat', 'statx', 'readlink', 'getdents64')})
                matches = list(EXEC.finditer(text))
                if not matches:
                    continue
                assert len(matches) == 1, (label, trace.name, matches)
                m = matches[0]
                last = EXIT.search(text)
                assert last, (label, trace.name)
                executable = resolve(ast.literal_eval(m[2]))
                argv = [ast.literal_eval(token) for token in re.findall(STRING, m[3])]
                assert not FORBIDDEN.search(executable.name), (executable, argv)
                event = {'exe': str(executable), 'argv': argv, 'start': m[1], 'end': last[1],
                         'exit': int(last[2]), 'pid': trace.name.rsplit('.', 1)[-1]}
                assert Decimal(event['end']) >= Decimal(event['start']), event
                if executable == cx:
                    event['kind'] = 'cx'
                elif executable == cxc:
                    if '-c' in argv:
                        assert '--backend=native' in argv and '--compile-device=cpu' in argv, argv
                        assert '--strict' not in argv, 'explicit Ordinary mode must not assert a Strict proof'
                        sources = [resolve(arg) for arg in argv if arg.endswith('.cpp')]
                        assert len(sources) == 1 and sources[0].parent.parent == root, sources
                        name = sources[0].parent.name
                        assert name in products and sources[0].name == f'{name}_unit.cpp', sources
                        event.update(kind='compile', package=name, source=str(sources[0]), output=str(flag(argv, '-o')))
                    elif '--linker=cxclinker' in argv:
                        assert '--backend=native' in argv, argv
                        event.update(kind='link', output=str(flag(argv, '-o')),
                                     inputs=[str(resolve(arg)) for arg in argv if arg.endswith(('.o', '.obj'))])
                    else:
                        assert any(arg in argv for arg in ('--version', 'sdk')), argv
                        event['kind'] = 'query'
                else:
                    assert executable.is_relative_to(root) and executable.name == 'app', (executable, argv)
                    event['kind'] = 'target'
                found.append(event)
            assert sum(e['kind'] == 'cx' for e in found) == 1, found
            found.sort(key=lambda e: Decimal(e['start']))
            print(label + '_actual_process_counts=' + json.dumps(dict(Counter(e['kind'] for e in found)), sort_keys=True) +
                  f' file_calls={json.dumps(dict(file_calls), sort_keys=True)} trace_bytes={bytes_total}', flush=True)
            return found

        def invoke(label, flags, expected):
            nonlocal count
            prefix = receipts / f'{label}.trace'
            cmd = [str(cx), '-C', str(root), *map(str, flags)]
            call = [args.strace, '-ff', '-ttt', '-s', '8192', '-e',
                    'trace=execve,exit,exit_group,connect,openat,newfstatat,statx,readlink,getdents64',
                    '-o', str(prefix), *cmd]
            tick = time.monotonic_ns()
            result = subprocess.run(call, cwd=base, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - tick
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            traces = sorted(receipts.glob(prefix.name + '.*'))
            assert traces, label
            events = read_trace(traces, label)
            (receipts / f'{label}.events.json').write_text(json.dumps(events, indent=2), encoding='utf-8')
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}', flush=True)
            if expected == 'reject':
                assert result.returncode != 0, (cmd, result.stdout, result.stderr)
            else:
                assert result.returncode == expected, (cmd, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout), events

        def overlap(compiles):
            intervals = [(Decimal(e['start']), 1) for e in compiles] + [(Decimal(e['end']), -1) for e in compiles]
            active = peak = 0
            for _, change in sorted(intervals):
                active += change
                assert active >= 0
                peak = max(peak, active)
            assert active == 0
            return peak

        def schedule(report, label, expected):
            assert report['schema'] == 'cx-native-package-schedule/1' and report['status'] == expected, report
            assert report['plannedActions'] == 12 and report['dependencyEdges'] == 13, report
            assert report['requestedJobs'] == report['effectiveJobs'] == jobs, report
            assert 0 <= report['peakActive'] <= jobs and report['elapsedUs'] > 0, report
            actions = {row['id']: row for row in report['actions']}
            assert len(actions) == len(report['actions']) == len(needs) and set(actions) == set(needs)
            assert all(set(actions[id]['needs']) == deps for id, deps in needs.items())
            for row in actions.values():
                if row['status'] == 'skipped':
                    assert all(row[key] is None for key in ('startUs', 'finishUs', 'startOrdinal', 'finishOrdinal')), row
                else:
                    assert row['status'] in ('succeeded', 'failed') and row['readyUs'] is not None, row
                    assert row['readyUs'] <= row['startUs'] <= row['finishUs'], row
                    assert row['startOrdinal'] < row['finishOrdinal'], row
                    for dep in row['needs']:
                        assert actions[dep]['status'] == 'succeeded'
                        assert actions[dep]['finishOrdinal'] < row['startOrdinal']
                        assert actions[dep]['finishUs'] <= row['startUs']
            print(label + '_actual_schedule=' + json.dumps({k: v for k, v in report.items() if k != 'actions'}, sort_keys=True), flush=True)
            return actions

        def success(doc, events, label):
            assert doc['nativePackageMode'] == 'ordinary-native', doc.keys()
            report = doc['nativeSchedule']
            actions = schedule(report, label, 'succeeded')
            assert report['started'] == report['succeeded'] == report['readyPushes'] == report['readyPops'] == 12, report
            assert report['failed'] == report['skipped'] == 0 and report['peakActive'] == 2, report
            assert report['failureObservedUs'] is None and report['failureOrdinal'] is None and report['runtimeFailed'] is False
            compiles = [e for e in events if e['kind'] == 'compile']
            links = [e for e in events if e['kind'] == 'link']
            targets = [e for e in events if e['kind'] == 'target']
            by_package = {e['package']: e for e in compiles}
            assert len(compiles) == len(by_package) == len(products) and set(by_package) == set(products)
            assert all(e['exit'] == 0 for e in compiles)
            assert overlap(compiles) == jobs, compiles
            for consumer, deps in products.items():
                for provider in deps:
                    assert Decimal(by_package[provider]['end']) <= Decimal(by_package[consumer]['start']), (provider, consumer, by_package)
            link, = links
            target, = targets
            assert link['exit'] == 0 and target['exit'] == 42
            assert max(Decimal(e['end']) for e in compiles) <= Decimal(link['start'])
            assert Decimal(link['end']) <= Decimal(target['start'])
            assert Counter(link['inputs']) == Counter(e['output'] for e in compiles), link
            assert set(doc['packageObjects']) == set(products), doc['packageObjects']
            outputs = {}
            for node, paths in doc['packageObjects'].items():
                assert len(paths) == 1, (node, paths)
                path = resolve(paths[0])
                assert path.is_relative_to(root) and path.is_file() and path.read_bytes()[:4] == b'\x7fELF', path
                assert path.name == Path(by_package[node]['output']).name, (path, by_package[node])
                outputs[node] = path
            app = resolve(doc['outputs']['app'])
            assert app.is_relative_to(root) and app.read_bytes()[:4] == b'\x7fELF'
            assert Path(target['exe']) == app
            assert all(path.parent == app.parent for path in outputs.values()), outputs
            proof = doc['build']['linkDetails']['app']['nativeLink']['proof']
            assert proof['linker'] == 'cxclinker' and proof['scope'] == 'native-link-scope-v1'
            assert proof['accepted'] is True and proof['validatedInputs'] is True and proof['validatedImage'] is True
            assert proof['executableBytes'] == app.stat().st_size, proof
            print(label + '_physical=' + json.dumps({'compilerPeak': overlap(compiles),
                   'compileChildren': len(compiles), 'linkChildren': len(links), 'targetChildren': len(targets),
                   'objectBytes': sum(p.stat().st_size for p in outputs.values()), 'executableBytes': app.stat().st_size,
                   'linkObjects': proof['objects'], 'linkRelocations': proof['relocations']}, sort_keys=True), flush=True)
            return app, outputs

        common = ['run', '--mode', 'ordinary-native', '--offline', '-p', 'app', '-j', str(jobs), '--json']
        first_doc, first_events = invoke('valid-dag-run', common, 42)
        app, objects = success(first_doc, first_events, 'valid_dag')
        previous = app.read_bytes()
        previous_objects = {node: path.read_bytes() for node, path in objects.items()}
        parent = app.parent.parent
        prior_generations = {p.name for p in parent.iterdir()}
        assert not any(name.startswith('.pending-') for name in prior_generations)

        # No implicit Ordinary fallback for the default Strict route.
        strict, strict_events = invoke('implicit-strict-refusal', ['run', '--offline', '-p', 'app', '-j', str(jobs), '--json'], 'reject')
        assert not any(e['kind'] in ('compile', 'link', 'target') for e in strict_events), strict_events
        assert app.read_bytes() == previous and {p.name for p in parent.iterdir()} == prior_generations
        print('actual_default_strict_refusal=' + json.dumps(strict.get('diagnostics', strict.get('error')), sort_keys=True), flush=True)

        # Modify real input at an upstream source path. No synthetic delay,
        # no fabricated worker failure, and no old executable may be run.
        bad_leaf.write_text('extern "C" int leaf00_value() noexcept { return absent_changed_source; }\n')
        bad, bad_events = invoke('failed-upstream-run', common, 'reject')
        failure_report = bad['safety']['nativeSchedule']
        failure = schedule(failure_report, 'failed_upstream', 'failed')
        assert failure['product/leaf00']['status'] == 'failed' and failure_report['failed'] == 1
        assert failure['product/mid00']['status'] == failure['product/app']['status'] == failure['link/app']['status'] == 'skipped'
        assert failure_report['failureObservedUs'] is not None and failure_report['failureOrdinal'] is not None
        assert all(row['startOrdinal'] is None or row['startOrdinal'] < failure_report['failureOrdinal'] for row in failure.values())
        assert failure_report['started'] == failure_report['failed'] + failure_report['succeeded']
        assert failure_report['started'] + failure_report['skipped'] == 12
        compiles = [e for e in bad_events if e['kind'] == 'compile']
        assert {e['package'] for e in compiles} == {id.removeprefix('product/') for id, row in failure.items() if row['startUs'] is not None}
        bad_child, = [e for e in compiles if e['package'] == leaves[0]]
        assert bad_child['exit'] != 0 and overlap(compiles) <= jobs
        assert not [e for e in bad_events if e['kind'] in ('link', 'target')]
        assert app.read_bytes() == previous and {p.name for p in parent.iterdir()} == prior_generations
        assert all(path.read_bytes() == previous_objects[name] for name, path in objects.items())
        print('actual_failed_upstream=' + json.dumps(bad.get('diagnostics', bad.get('error')), sort_keys=True), flush=True)

        bad_leaf.write_bytes(original)
        restored_doc, restored_events = invoke('restored-dag-run', common, 42)
        restored, _ = success(restored_doc, restored_events, 'restored_dag')
        assert restored != app and app.read_bytes() == previous, 'restoration reused or changed old generation'
        assert len({p.name for p in parent.iterdir()} - prior_generations) == 1
        assert not any(p.name.startswith('.pending-') for p in parent.iterdir())
        print(f'S24_NATIVE_DAG_TRACE_PASS invocations={count} selected_products={len(products)} scheduler_actions={len(needs)} payload_functions={len(leaves) * payload_count} jobs={jobs}', flush=True)


if __name__ == '__main__':
    main()

