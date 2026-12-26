#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual S23 offline dependency resolution/lock/action graph fixture."""
import argparse
import ast
import json
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path

STRING = r'"(?:[^"\\]|\\.)*"'
EXEC = re.compile(r'execve\((' + STRING + r'), \[(.*?)\],.*\)\s+=\s+0$')
PID = re.compile(r'^\s*(?:\[pid\s+)?(\d+)\]?\s+')
WORK = ('gatheredNodes', 'gatherReuses', 'gatherEdges', 'visitedNodes', 'visitReuses',
        'dependencyEdges', 'visitEdgesExamined', 'configRequests', 'configReuses',
        'constraintChecks', 'constraintOccurrences', 'constraintCopies', 'solveCalls',
        'solveBindingsExamined', 'candidateChecks', 'backtracks', 'indexReads',
        'indexBytes', 'indexReleaseChecks', 'indexDependencyChecks', 'indexBindingChecks',
        'indexWalkVisits', 'mounts', 'mountReuses', 'maxDepth', 'elapsedNs')


def exec_rows(trace):
    pending, found = {}, []
    for raw in trace.splitlines():
        match = PID.match(raw)
        pid = match.group(1) if match else ''
        line = raw[match.end():] if match else raw
        if 'execve(' in line and '<unfinished ...>' in line:
            pending[pid] = line.replace('<unfinished ...>', '').rstrip()
            continue
        if '<... execve resumed>' in line:
            if pid not in pending:
                continue
            line = pending.pop(pid) + line.split('<... execve resumed>', 1)[1]
        match = EXEC.search(line)
        if match:
            found.append((ast.literal_eval(match.group(1)), [ast.literal_eval(x) for x in re.findall(STRING, match.group(2))]))
    return found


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
    with tempfile.TemporaryDirectory(prefix='s23-offline-resolver-', dir=args.work) as tmp:
        base = Path(tmp).resolve()
        root, registry = base / 'workspace', base / 'private-index'
        root.mkdir()
        registry.mkdir()
        caller = base / 'caller'
        caller.mkdir()
        home = base / 'home'
        home.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(home), CX_CXC=str(cxc), CX_INDEX=str(registry),
                   CX_SOURCE_ROOT=str(registry / 'sources'), NO_COLOR='1', LC_ALL='C')
        # Offline path is the actual product contract. The fixture has no
        # remote URLs or authored scripts/commands to execute.
        offline = ['--offline', '--index-dir', registry, '--json']

        def write(path, content):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding='utf-8')
            return path

        def invoke(label, flags, *, expected=0, cwd=caller):
            nonlocal count
            trace_file = receipts / f'{label}.strace'
            command = [str(cx), *map(str, flags)]
            traced = [args.strace, '-f', '-s', '8192', '-e',
                      'trace=execve,openat,newfstatat,statx,readlink,getdents64,connect',
                      '-o', str(trace_file), *command]
            tick = time.monotonic_ns()
            result = subprocess.run(traced, cwd=cwd, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - tick
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            trace = trace_file.read_text(errors='replace')
            executed = exec_rows(trace)
            assert len(executed) == 1 and Path(executed[0][0]).resolve() == cx, (label, executed)
            assert not re.search(r'connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b', trace), (label, 'unexpected IP connect')
            calls = {name: len(re.findall(r'\b' + name + r'\(', trace))
                     for name in ('openat', 'newfstatat', 'statx', 'readlink', 'getdents64', 'connect')}
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed} cx_execs={len(executed)} trace_bytes={trace_file.stat().st_size} file_calls={json.dumps(calls, sort_keys=True)}', flush=True)
            if expected == 'reject':
                assert result.returncode != 0, (command, result.stdout, result.stderr)
            else:
                assert result.returncode == expected, (command, result.returncode, result.stdout, result.stderr)
            doc = json.loads(result.stdout)
            return doc, trace

        def library(place, name, version, module, deps=()):
            manifest = (f'[package]\nname = "{name}"\nversion = "{version}"\ncpp = 23\n'
                        f'exports = ["{module}"]\n\n[toolchain]\ncompiler = "cxc"\nchannel = "stable"\n')
            if deps:
                manifest += '\n[dependencies]\n' + ''.join(f'{alias} = "{value}"\n' for alias, value in deps)
            write(place / 'cx.toml', manifest)
            # Actual authored source, only catalogued and read. Never built.
            write(place / 'src/library.cppm', f'export module {module};\nexport constexpr int value() {{ return 42; }}\n')

        def publish(checkout, name, version, module, deps=()):
            src = registry / 'sources' / checkout
            library(src, name, version, module, deps)
            # The local index writer has no --offline switch; all sources
            # and index paths are task-owned, with audited no IP/foreign exec.
            data, _ = invoke('index-' + checkout, ['registry', 'index', 'add', '--index-dir', registry,
                                                   '--owner', 'trace-owner', '--project', checkout,
                                                   '--json'], cwd=src)
            assert data['added'] == [f'{name}@{version}'], data
            assert data['changed'] is True, data
            # The product creates actual source metadata. No manual hash or
            # digest comparison is performed by this fixture.

        publish('core-12', 'trace-core', '1.2.0', 'trace.core')
        publish('core-13', 'trace-core', '1.3.0', 'trace.core')
        publish('adapter-10', 'trace-adapter', '1.0.0', 'trace.adapter', [('trace-core', '1.2.0')])
        publish('addon-10', 'trace-addon', '1.0.0', 'trace.addon', [('trace-core', '1.2.0')])
        publish('addon-11', 'trace-addon', '1.1.0', 'trace.addon', [('trace-core', '1.3.0')])
        publish('unused-10', 'trace-unused', '1.0.0', 'trace.unused')
        index = json.loads((registry / 'index.json').read_bytes())
        assert index['format'] == 'cx-index/1'
        assert {name: [v['version'] for v in rec['versions']] for name, rec in index['packages'].items()} == {
            'trace-core': ['1.2.0', '1.3.0'], 'trace-adapter': ['1.0.0'],
            'trace-addon': ['1.0.0', '1.1.0'], 'trace-unused': ['1.0.0']}
        index_bytes = (registry / 'index.json').stat().st_size

        branches = [f'branch{i:02}' for i in range(24)]
        local_members = ['app', 'shared', 'bonus', *branches]
        write(root / 'cx.toml', '[workspace]\ndefault = "app"\n\n[workspace.members]\n' +
              ''.join(f'{name} = "{name}"\n' for name in local_members))
        library(root / 'shared', 'shared', '0.1.0', 'trace.shared')
        library(root / 'bonus', 'bonus', '0.1.0', 'trace.bonus')
        for name in branches:
            library(root / name, name, '0.1.0', 'trace.' + name,
                    [('shared', 'workspace'), ('trace-core', '^1.2.0')])
        app_text = ('[package]\nname = "app"\nversion = "0.1.0"\ncpp = 23\n\n'
                    '[toolchain]\ncompiler = "cxc"\nchannel = "stable"\n\n[dependencies]\n'
                    + ''.join(f'{name} = "workspace"\n' for name in branches)
                    + 'trace-core = "^1.2.0"\ntrace-adapter = "1.0.0"\ntrace-addon = "^1.0.0"\n'
                    '\n[features]\nextra = false\n\n[feature.extra.dependencies]\nbonus = "workspace"\n')
        app = write(root / 'app/cx.toml', app_text)
        write(root / 'app/src/main.cpp', 'int main() { return 42; }\n')
        lock = root / 'cx.lock'
        assert not lock.exists()
        core, adapter, addon = 'cx-index:trace-core', 'cx-index:trace-adapter', 'cx-index:trace-addon'

        def expected(feature):
            nodes = {'app', 'shared', core, adapter, addon, *branches}
            edges = {('app', name, 'dependency') for name in [*branches, core, adapter, addon]}
            edges |= {(name, provider, 'dependency') for name in branches for provider in ('shared', core)}
            edges |= {(adapter, core, 'dependency'), (addon, core, 'dependency')}
            if feature:
                nodes.add('bonus')
                edges.add(('app', 'bonus', 'dependency'))
            return nodes, edges

        def report_work(doc, label):
            work = doc['resolverWork']
            assert all(type(work[key]) is int and work[key] >= 0 for key in WORK), work
            assert work['gatheredNodes'] <= 4096 and work['visitedNodes'] <= 4096, work
            assert work['gatherEdges'] <= 65536 and work['dependencyEdges'] <= 65536 and work['maxDepth'] <= 128, work
            print(label + '_resolver_work=' + json.dumps(work, sort_keys=True), flush=True)
            return work

        def validate_graph(doc, label, trace, *, feature=False, fresh=False, retained=False):
            nodes, edges = expected(feature)
            assert set(doc['packages']) == nodes, doc['packages'].keys()
            raw = doc['edges']
            assert {(e['from'], e['to'], e['role']) for e in raw} == edges and len(raw) == len(edges), raw
            for e in raw:
                assert isinstance(e['alias'], str) and isinstance(e['constraint'], str), e
                version = '1.2.0' if e['to'] == core else '1.0.0' if e['to'] in (adapter, addon) else '0.1.0'
                assert e['selectedVersion'] == version, e
            graph = doc['packageActionGraph']
            assert graph['schema'] == 'cx-package-action-graph/1' and graph['status'] == 'resolved', graph
            assert graph['target'] == 'linux-x64' and graph['roots'] == ['product/app'], graph
            actions = {row['id']: row for row in graph['actions']}
            ids = {'product/' + node for node in nodes}
            assert len(actions) == len(graph['actions']) == len(nodes) and set(actions) == ids
            action_edges = {('product/' + consumer, 'product/' + provider, role) for consumer, provider, role in edges}
            assert {(e['from'], e['to'], e['role']) for e in graph['edges']} == action_edges
            assert len(graph['edges']) == len(edges)
            order = graph['order']
            positions = {action: i for i, action in enumerate(order)}
            assert len(order) == len(positions) == len(nodes) and set(positions) == ids
            assert all(positions[provider] < positions[consumer] for consumer, provider, _ in action_edges)
            for node in nodes:
                action = actions['product/' + node]
                assert action['package'] == node and action['role'] == 'target' and action['target'] == 'linux-x64' and action['cpp'] == 23, action
                expected_version = '1.2.0' if node == core else '1.0.0' if node in (adapter, addon) else '0.1.0'
                assert action['version'] == expected_version, action
                assert set(action['needs']) == {'product/' + provider for consumer, provider, _ in edges if consumer == node}, action
            assert actions['product/app']['features']['extra'] is feature, actions['product/app']
            gw = graph['work']
            assert gw['selectedNodes'] == gw['actionNodes'] == len(nodes), gw
            assert gw['dependencyEdges'] == gw['actionEdges'] == len(edges), gw
            assert gw['topologyChecks'] > 0, gw
            rw = report_work(doc, label)
            assert rw['visitedNodes'] == len(nodes) and rw['dependencyEdges'] == len(edges), rw
            assert rw['gatherReuses'] > 0 and rw['visitReuses'] > 0 and rw['configReuses'] > 0, rw
            if fresh:
                assert rw['indexReads'] == 1 and rw['indexBytes'] == index_bytes, rw
                assert rw['candidateChecks'] > 3 and rw['backtracks'] >= 1, rw
                assert rw['indexReleaseChecks'] == 6, rw
            if retained:
                assert rw['indexReads'] == rw['indexBytes'] == rw['indexReleaseChecks'] == 0, rw
            # Reading the local index metadata is expected (including unused
            # package records). Opening the unused source tree is not.
            assert 'unused-10/' not in trace and 'unused-10"' not in trace, (label, 'unselected source access')
            print(label + '_action_work=' + json.dumps(gw, sort_keys=True), flush=True)
            return graph['request']

        common = ['-C', root]
        doc, trace = invoke('fresh-plan', [*common, 'project', 'plan', '-p', 'app', *offline])
        assert doc['format'] == 'cx-plan/1' and doc['status'] == 'planned' and not doc['blockers'], doc
        base_request = validate_graph(doc, 'fresh_plan', trace, fresh=True)
        assert not lock.exists(), 'read-only planning published lock'

        doc, trace = invoke('fresh-lock', [*common, 'lock', '-p', 'app', *offline])
        assert doc['format'] == 'cx-resolution/1' and doc['status'] == 'resolved' and doc['packageOnly'] is True and doc['compiler'] is None, doc
        assert validate_graph(doc, 'fresh_lock', trace) == base_request
        lock_base = lock.read_bytes()
        initial = json.loads(lock_base)
        assert initial['format'] == 1 and base_request in initial['requests'], initial.keys()

        def check_lock_entry(entry, feature):
            nodes, edges = expected(feature)
            assert entry['schema'] == 2 and entry['resolver'] == 2 and entry['roots'] == ['app'] and entry['packageOnly'] is True, entry.keys()
            assert set(entry['packages']) == nodes
            for node, row in entry['packages'].items():
                expected_deps = {provider for consumer, provider, _ in edges if consumer == node}
                assert set(row['edges']['dependencies']) == expected_deps
                assert row['edges']['devDependencies'] == row['edges']['privateDependencies'] == row['edges']['tools'] == []
                expected_version = '1.2.0' if node == core else '1.0.0' if node in (adapter, addon) else '0.1.0'
                assert row['config']['version'] == expected_version
            assert entry['packages']['app']['config']['features']['extra'] is feature

        check_lock_entry(initial['requests'][base_request], False)
        doc, trace = invoke('locked-sync', [*common, 'sync', '-p', 'app', '--locked', *offline])
        assert doc['format'] == 'cx-resolution/1' and doc['packageOnly'] is True and doc['compiler'] is None, doc
        assert validate_graph(doc, 'locked_sync', trace, retained=True) == base_request
        assert lock.read_bytes() == lock_base, 'sync changed accepted lock'
        doc, trace = invoke('locked-tree', ['--manifest-path', app, 'pkg', 'tree', '--locked', *offline])
        assert doc['format'] == 'cx-dependencies/1' and doc['status'] == 'resolved', doc
        assert validate_graph(doc, 'locked_tree', trace, retained=True) == base_request
        assert lock.read_bytes() == lock_base
        assert not (caller / 'cx.lock').exists() and not (caller / '.cx').exists()

        def reject(label, flags, *, code=None, contains=None, prior=None, blocked=False):
            doc, trace = invoke(label, flags, expected='reject')
            if blocked:
                graph = doc['packageActionGraph']
                assert graph['status'] != 'resolved' and not graph['actions'] and not graph['order'], graph
                assert doc['blockers'], doc
            else:
                assert doc['status'] in ('invalid', 'blocked', 'error', 'failed'), doc
                if code is not None:
                    assert doc['error']['code'] == code, doc
                if contains is not None:
                    assert contains in json.dumps(doc, ensure_ascii=False), doc
            if prior is not None:
                assert lock.read_bytes() == prior, label
            if 'resolverWork' in doc:
                report_work(doc, label)
            print(label + '_actual_reject=' + json.dumps(doc.get('diagnostics', doc.get('blockers', doc.get('error'))), sort_keys=True), flush=True)

        reject('unknown-locked-feature-context', [*common, 'pkg', 'tree', '-p', 'app', '--feature', 'extra', '--locked', *offline],
               code='locked', prior=lock_base)

        doc, trace = invoke('feature-lock', [*common, 'lock', '-p', 'app', '--feature', 'extra', *offline])
        assert doc['packageOnly'] is True and doc['compiler'] is None
        extra_request = validate_graph(doc, 'feature_lock', trace, feature=True)
        assert extra_request != base_request
        lock_multi = lock.read_bytes()
        multi = json.loads(lock_multi)
        assert multi['requests'][base_request] == initial['requests'][base_request], 'existing base request replaced'
        check_lock_entry(multi['requests'][extra_request], True)
        doc, trace = invoke('feature-locked-tree', [*common, 'pkg', 'tree', '-p', 'app', '--feature', 'extra', '--locked', *offline])
        assert validate_graph(doc, 'feature_locked_tree', trace, feature=True, retained=True) == extra_request
        assert lock.read_bytes() == lock_multi

        # Source-only actual conflicts; prior accepted lock cannot be replaced
        # by any unresolved or stale selected context. Never execute package code.
        app.write_text(app_text.replace('trace-addon = "^1.0.0"', 'trace-addon = "1.1.0"'))
        reject('actual-version-conflict', [*common, 'lock', '-p', 'app', *offline], code='version', prior=lock_multi)
        reject('blocked-action-conflict', [*common, 'project', 'plan', '-p', 'app', *offline], blocked=True, prior=lock_multi)
        app.write_text(app_text)
        shared = root / 'shared/cx.toml'
        original_shared = shared.read_text()
        shared.write_text(original_shared + '\n[dependencies]\nbranch00 = "workspace"\n')
        reject('actual-dependency-cycle', [*common, 'lock', '-p', 'app', *offline], code='cycle', prior=lock_multi)
        shared.write_text(original_shared)
        app.write_text(app_text.replace('trace-adapter = "1.0.0"', 'trace-absent = "9.9.9"'))
        reject('missing-index-package', [*common, 'lock', '-p', 'app', *offline], code='version', prior=lock_multi)
        app.write_text(app_text)
        branch = root / 'branch00/cx.toml'
        original_branch = branch.read_text()
        branch.write_text(original_branch.replace('shared = "workspace"\n', ''))
        reject('stale-locked-edge', [*common, 'pkg', 'tree', '-p', 'app', '--locked', *offline], code='locked', prior=lock_multi)
        branch.write_text(original_branch)
        # Real same-source recovery (no new lock or scheduler action); all
        # known valid prior context identities are usable again.
        doc, trace = invoke('restored-base-locked-tree', [*common, 'pkg', 'tree', '-p', 'app', '--locked', *offline])
        assert validate_graph(doc, 'restored_base', trace, retained=True) == base_request
        assert lock.read_bytes() == lock_multi
        print(f'S23_OFFLINE_DEPENDENCY_GRAPH_TRACE_PASS invocations={count} owned_releases=6 base_nodes=29 base_edges=77 feature_nodes=30 feature_edges=78', flush=True)


if __name__ == '__main__':
    main()

