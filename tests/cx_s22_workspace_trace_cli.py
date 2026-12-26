#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real S22 explicit/structured workspace model and Native CLI trace."""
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
WORK = ('ancestorProbes', 'manifestReads', 'manifestFiles', 'manifestBytes', 'manifestNodes', 'manifestReuses',
        'packageEvaluations', 'packageCacheHits', 'workspaceAliases', 'aliasIdentityChecks',
        'manifestDirectoryEntries', 'patternDirectories', 'patternEntries', 'patternCompiles', 'patternMatches',
        'patternStepBudgetReserved', 'elapsedNs')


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
    with tempfile.TemporaryDirectory(prefix='s22-moderate-workspace-', dir=args.work) as tmp:
        base = Path(tmp).resolve()
        env = {**os.environ, 'CX_CXC': str(cxc), 'NO_COLOR': '1', 'LC_ALL': 'C'}
        env['HOME'] = str(base / 'home')
        (base / 'home').mkdir()
        workspace = base / 'workspace'
        workspace.mkdir()
        outsider = base / 'unrelated-cwd'
        outsider.mkdir()

        def write(path, text):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding='utf-8')
            return path

        def call(label, flags, *, expected=0, compiler_allowed=False, expected_target=None, cwd=outsider):
            nonlocal count
            trace_file = receipts / f'{label}.strace'
            command = [str(cx), *map(str, flags)]
            traced = [args.strace, '-f', '-s', '8192', '-e', 'trace=execve,openat,newfstatat,statx,readlink,getdents64',
                      '-o', str(trace_file), *command]
            start = time.monotonic_ns()
            result = subprocess.run(traced, cwd=cwd, env=env, capture_output=True, timeout=120)
            elapsed = time.monotonic_ns() - start
            count += 1
            (receipts / f'{label}.stdout').write_bytes(result.stdout)
            (receipts / f'{label}.stderr').write_bytes(result.stderr)
            trace = trace_file.read_text(errors='replace')
            executed = exec_rows(trace)
            assert executed and Path(executed[0][0]).resolve() == cx, executed
            compilers, targets = [], []
            for name, argv in executed[1:]:
                executable = Path(name)
                if not executable.is_absolute():
                    executable = cwd / executable
                executable = executable.resolve()
                if executable == cxc:
                    compilers.append(argv)
                elif expected_target is not None and executable.name == expected_target and executable.is_relative_to(workspace):
                    assert executable.read_bytes()[:4] == b'\x7fELF', executable
                    targets.append(executable)
                else:
                    raise AssertionError(f'{label}: unexpected successful process: {name}: {argv}')
            if not compiler_allowed:
                assert not compilers and not targets, (label, executed)
            assert len(targets) == (1 if expected_target is not None else 0), (label, executed)
            file_calls = {name: len(re.findall(r'\b' + name + r'\(', trace)) for name in ('openat', 'newfstatat', 'statx', 'readlink', 'getdents64')}
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed} cx_execs=1 native_execs={len(compilers)} target_execs={len(targets)} trace_bytes={trace_file.stat().st_size} actual_file_calls={json.dumps(file_calls, sort_keys=True)}', flush=True)
            if expected == 'reject':
                assert result.returncode != 0, (command, result.stdout, result.stderr)
            else:
                assert result.returncode == expected, (command, result.returncode, result.stdout, result.stderr)
            return result, trace, compilers, targets

        def json_result(result):
            return json.loads(result.stdout)

        def observed_work(doc, label):
            work = doc['work']
            assert all(type(work[key]) is int and work[key] >= 0 for key in WORK), work
            assert work['ancestorProbes'] <= 256 and work['manifestFiles'] <= 128, work
            assert work['manifestBytes'] <= 32 * 1024 * 1024 and work['manifestNodes'] <= 262144, work
            assert work['workspaceAliases'] <= 4096, work
            assert work['patternStepBudgetReserved'] <= 2_000_000_000, work
            print(label + '_work=' + json.dumps(work, sort_keys=True), flush=True)
            return work

        count_members = 64
        aliases = [f'member{i:02}' for i in range(count_members)]
        selected, testing = aliases[-1], aliases[-2]
        def member_text(alias, rel, *, kind='app'):
            return (f'[package]\nname = "{alias}"\nversion = "0.1.0"\ncpp = 26\n\n'
                    '[toolchain]\nchannel = "stable"\ncompiler = "cxc"\n\n')
        def native_text(alias, rel, kind='app'):
            return (f'[native]\nkind = "{kind}"\nmodules = false\noutput = "{alias}"\n'
                    f'sources = ["{rel}/main.cpp"]\n' + ('label = "bounded-native-test"\n' if kind == 'test' else ''))
        def make_member(root, alias, rel, *, value=1, kind='app', fragment=False):
            primary = member_text(alias, rel, kind=kind)
            native = native_text(alias, rel, kind)
            if fragment:
                write(root / rel / 'cx.toml', primary)
                write(root / rel / 'cx.native.toml', native)
            else:
                write(root / rel / 'cx.toml', primary + native)
            write(root / rel / 'main.cpp', f'int main() {{ return {value}; }}\n')

        root_text = '[workspace]\ndefault = "member00"\n\n[workspace.members]\n'
        root_text += ''.join(f'{a} = "members/{a}"\n' for a in aliases[:32])
        write(workspace / 'cx.toml', root_text)
        write(workspace / 'cx.more.toml', '[workspace.members]\n' + ''.join(f'{a} = "members/{a}"\n' for a in aliases[32:]))
        for alias in aliases:
            make_member(workspace, alias, 'members/' + alias,
                        value=(42 if alias == selected else 0 if alias == testing else 1),
                        kind='test' if alias == testing else 'app', fragment=alias == selected)
        # Explicit declarations need not discover descendants of this unrelated
        # subtree. A malformed unlisted manifest is not a workspace member.
        noise = workspace / 'noise'
        noise.mkdir()
        write(noise / 'cx.toml', 'this is not valid TOML!\n')
        for i in range(2048):
            write(noise / f'decoy-{i:04}.txt', 'x')

        whole, trace, _, _ = call('whole-explicit-config', ['-C', workspace, 'project', 'config', '--workspace', '--check', '--json'])
        model = json_result(whole)
        assert model['format'] == 'cx-config-check/1' and model['status'] == 'valid', model
        assert {(row['alias'], row['name'], row['cpp']) for row in model['packages']} == {(a, a, 26) for a in aliases}
        full_work = observed_work(model, 'whole_explicit')
        assert full_work['manifestReads'] == count_members + 1 and full_work['manifestFiles'] == count_members + 3, full_work
        root_bytes = sum((workspace / n).stat().st_size for n in ('cx.toml', 'cx.more.toml'))
        all_member_bytes = sum((workspace / 'members' / a / 'cx.toml').stat().st_size for a in aliases)
        selected_fragment_bytes = (workspace / 'members' / selected / 'cx.native.toml').stat().st_size
        assert full_work['manifestBytes'] == root_bytes + all_member_bytes + selected_fragment_bytes, full_work
        assert full_work['packageEvaluations'] == count_members and full_work['workspaceAliases'] == count_members, full_work
        assert full_work['aliasIdentityChecks'] == count_members, full_work
        assert full_work['manifestDirectoryEntries'] < 4 * count_members + 16, full_work
        assert full_work['patternDirectories'] == full_work['patternEntries'] == full_work['patternCompiles'] == full_work['patternMatches'] == full_work['patternStepBudgetReserved'] == 0, full_work
        assert '/noise/' not in trace and 'decoy-' not in trace, 'explicit workspace descended into unrelated noise'

        # Nearest member starts from an explicit path while cwd is unrelated.
        # The selected fragment must be parsed once, then reused when needed.
        child = workspace / 'members' / selected / 'cx.toml'
        actual, trace, _, _ = call('nearest-fragment-config', ['--manifest-path', child, 'project', 'config', '--check', '--json'])
        selected_model = json_result(actual)
        assert selected_model['status'] == 'valid' and [row['alias'] for row in selected_model['packages']] == [selected], selected_model
        child_work = observed_work(selected_model, 'nearest_fragment')
        assert child_work['manifestReads'] == 2 and child_work['manifestFiles'] == 4, child_work
        assert child_work['manifestBytes'] == root_bytes + child.stat().st_size + selected_fragment_bytes, child_work
        assert child_work['packageEvaluations'] == 1 and child_work['workspaceAliases'] == count_members, child_work
        assert child_work['aliasIdentityChecks'] == count_members, child_work
        assert child_work['manifestReuses'] >= 1 and child_work['patternDirectories'] == 0, child_work
        assert '/noise/' not in trace and 'decoy-' not in trace
        # Default root selection and named late selection are real distinct user requests.
        for label, flags, chosen in [
                ('default-config', [], aliases[0]), ('late-explicit-config', ['-p', selected], selected)]:
            out, tr, _, _ = call(label, ['-C', workspace, 'project', 'config', *flags, '--check', '--json'])
            doc = json_result(out)
            assert doc['status'] == 'valid' and [row['alias'] for row in doc['packages']] == [chosen]
            wk = observed_work(doc, label)
            assert wk['manifestReads'] == 2 and wk['packageEvaluations'] == 1 and wk['workspaceAliases'] == count_members
            assert wk['patternDirectories'] == 0 and '/noise/' not in tr

        out, _, _, _ = call('selected-metadata', ['--manifest-path', child, 'project', 'metadata', '--json', '-p', selected])
        metadata = json_result(out)
        assert metadata['schema'] == 1 and Path(metadata['root']).resolve() == workspace and metadata['current'] == selected
        assert set(metadata['packages']) == {selected} and metadata['packages'][selected]['name'] == selected
        out, _, _, _ = call('selected-plan', ['-C', workspace, 'project', 'plan', '--json', '--offline', '-p', selected])
        plan = json_result(out)
        assert plan['format'] == 'cx-plan/1' and plan['readOnly'] is True and not plan['blockers'], plan
        assert plan['requestedCompiler'] == 'cxc', plan
        assert not (workspace / '.cx').exists() and not (workspace / 'cx.lock').exists(), 'readonly model mutated workspace'
        print('selected_plan=' + json.dumps({k: plan[k] for k in ('format', 'readOnly', 'requestedCompiler', 'blockers')}, sort_keys=True), flush=True)

        # A separate intentional discovery request uses bounded actual LinearRegex,
        # not the deprecated, unbounded implementation or unrequested scanning.
        pattern_root = base / 'patterns'
        pattern_root.mkdir()
        pattern_members = 16
        pattern_prefix = '[workspace]\ndefault = "pattern00"\n\n[workspace.members]\nmanual = "manual"\n\n[workspace.member-patterns]\n'
        def pattern_manifest(regex, engine='linear', limit=10000):
            return pattern_prefix + 'include = [{ regex = ' + json.dumps(regex) + ', mode = "full", engine = "' + engine + f'", max-steps = {limit} }}]\n'
        pf = write(pattern_root / 'cx.toml', pattern_manifest('group/pattern[0-9][0-9]'))
        make_member(pattern_root, 'manual', 'manual')
        for i in range(pattern_members):
            a = f'pattern{i:02}'
            make_member(pattern_root, a, 'group/' + a)
        make_member(pattern_root, 'unmatched', 'group/unmatched')
        out, _, _, _ = call('linear-members-config', ['-C', pattern_root, 'project', 'config', '--workspace', '--check', '--json'])
        doc = json_result(out)
        assert doc['status'] == 'valid' and {r['alias'] for r in doc['packages']} == {'manual', *[f'pattern{i:02}' for i in range(pattern_members)]}, doc
        pw = observed_work(doc, 'linear_pattern')
        assert pw['workspaceAliases'] == pattern_members + 1 and pw['patternCompiles'] == 1 and pw['patternMatches'] == 19, pw
        assert pw['patternStepBudgetReserved'] == 190000, pw
        assert 0 < pw['patternDirectories'] <= 64 and 0 < pw['patternEntries'] <= 256, pw

        # Actual read-only model rejections. No compiler or user program on any
        # malformed/ambiguous/schema/budget request, even if an old project exists.
        def invalid(label, cmd, *, contains=None, model_started=True):
            out, _, _, _ = call(label, cmd, expected='reject')
            try:
                doc = json_result(out)
            except ValueError:
                assert out.stderr, (label, out.stdout)
                doc = None
            if doc is not None:
                assert doc.get('status') == 'invalid' and doc.get('diagnostics'), doc
                print(label + '_diagnostic=' + json.dumps(doc['diagnostics'], sort_keys=True), flush=True)
                if model_started:
                    observed_work(doc, label)
                else:
                    assert 'work' not in doc, (label, doc)
                    if label == 'ambiguous-workspace-member':
                        assert doc['format'] == 'cx-error/1' and doc['ok'] is False and doc['exitCode'] == 1
                        assert doc['error'] == {'code': 'arguments', 'message': 'choose -p or --workspace'}, doc
            merged = (out.stdout + out.stderr).decode(errors='replace')
            if contains:
                assert contains in merged, (label, merged)
            return doc

        invalid('unknown-member', ['-C', workspace, 'project', 'config', '-p', 'not-listed', '--check', '--json'], contains='not-listed')
        invalid('ambiguous-workspace-member', ['-C', workspace, 'project', 'config', '--workspace', '-p', selected, '--check', '--json'], contains='choose -p or --workspace', model_started=False)
        make_member(workspace, 'unlisted', 'unlisted')
        invalid('unlisted-nearest-manifest', ['--manifest-path', workspace / 'unlisted/cx.toml', 'project', 'config', '--check', '--json'], contains='outside the member list')
        alias_fragment = write(workspace / 'cx.duplicate.toml', '[workspace.members]\nduplicate = "members/member00"\n')
        invalid('duplicate-alias-identity', ['-C', workspace, 'project', 'config', '--workspace', '--check', '--json'], contains='same package')
        alias_fragment.unlink()
        fragment = workspace / 'members' / selected / 'cx.native.toml'
        original_fragment = fragment.read_bytes()
        fragment.write_text('[native]\nkind = "app"\nkind = "test"\n')
        invalid('duplicate-toml-key', ['--manifest-path', child, 'project', 'config', '--check', '--json'])
        fragment.write_bytes(original_fragment)
        pf.write_text(pattern_manifest('('))
        invalid('invalid-linear-pattern', ['-C', pattern_root, 'project', 'config', '--workspace', '--check', '--json'], contains='linear regex compilation failed')
        pf.write_text(pattern_manifest('group/pattern[0-9][0-9]', 'ecmascript'))
        legacy = invalid('legacy-regex-engine', ['-C', pattern_root, 'project', 'config', '--workspace', '--check', '--json'])
        legacy_diagnostic, = legacy['diagnostics']
        assert legacy_diagnostic['code'] == 'toml' and legacy_diagnostic['field'] == 'workspace.member-patterns.include[0].engine', legacy_diagnostic
        assert legacy_diagnostic['message'] == 'expected one of ["linear"]' and legacy_diagnostic['line'] == 8 and legacy_diagnostic['column'] == 73, legacy_diagnostic
        assert Path(legacy_diagnostic['file']).resolve() == pf, legacy_diagnostic
        assert legacy['work']['patternCompiles'] == legacy['work']['packageEvaluations'] == 0, legacy['work']
        pf.write_text(pattern_manifest('group/pattern[0-9][0-9]', limit=1))
        invalid('linear-pattern-work-budget', ['-C', pattern_root, 'project', 'config', '--workspace', '--check', '--json'], contains='linear regex step budget exceeded')
        cap = base / 'fragments-limit'
        make_member(cap, 'fragment-cap', '.', value=42)
        for i in range(128):
            write(cap / f'cx.fragment-{i:03}.toml', '# genuine tiny fragment\n')
        invalid('manifest-fragment-budget', ['-C', cap, 'project', 'config', '--check', '--json'], contains='manifest file budget exceeded (128)')

        # Actual Native selected app build/run and distinct test package, no
        # dependency graph/resolver feature asserted, no foreign compiler.
        out, _, tools, _ = call('native-build-selected', ['-C', workspace, 'build', '-p', selected, '--offline', '-j1', '--json'], compiler_allowed=True)
        assert any('-c' in argv and '--strict' in argv and '--backend=native' in argv for argv in tools), tools
        assert any('--linker=cxclinker' in argv for argv in tools), tools
        build_doc = json_result(out)
        build_data = build_doc.get('data', build_doc)
        assert build_data['compiled'] == 1 and build_data['cached'] == 0 and len(build_data['units']) == 1, build_data
        checked = build_data['units'][0]['nativeSafety']
        assert checked['policy']['backend'] == 'native' and checked['policy']['rulesScope'] == 'native-language-rules-v1', checked
        assert checked['summary']['accepted'] is True and checked['summary']['validatedObject'] is True, checked
        sdk_report = build_data['compiler']['nativeSdk']
        assert sdk_report['capabilities']['strictRuleScope'] == 'native-language-rules-v1', sdk_report
        assert Path(sdk_report['driver']).resolve() == cxc, sdk_report
        link = next(iter(build_data['linkDetails'].values()))['nativeLink']['proof']
        assert link['linker'] == 'cxclinker' and link['accepted'] is True and link['validatedImage'] is True, link
        print('native_build_actual=' + json.dumps({'policy': checked['policy'], 'summary': checked['summary'], 'link': link}, sort_keys=True), flush=True)
        out, _, _, targets = call('native-run-selected', ['--manifest-path', child, 'run', '--offline', '-j1'],
                                  expected=42, compiler_allowed=True, expected_target=selected)
        app = targets[0]
        prior = app.read_bytes()
        out, _, tools, _ = call('native-test-member', ['-C', workspace, 'test', '-p', testing, '--offline', '-j1'],
                                 compiler_allowed=True, expected_target=testing)
        assert any('-c' in argv and '--strict' in argv for argv in tools) and any('--linker=cxclinker' in argv for argv in tools), tools
        fragment.write_text('[native]\nkind = "broken"\n')
        invalid('invalid-project-no-stale-run', ['--manifest-path', child, 'run', '--offline', '-j1'], model_started=False)
        assert app.read_bytes() == prior, 'rejected model modified previous executable'
        fragment.write_bytes(original_fragment)
        print(f'S22_NATIVE_WORKSPACE_TRACE_PASS invocations={count} explicit_members={count_members} pattern_members={pattern_members + 1} irrelevant_files=2048', flush=True)


if __name__ == '__main__':
    main()
