#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise actual clang-tidy paths, then explicitly labelled adapter negatives."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE = 'int main() { int* n = 0; return n == 0 ? 0 : 1; }\n'
FIXED = SOURCE.replace(' = 0', ' = nullptr').replace(' == 0', ' == nullptr')


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


class Suite:
    def __init__(self, args, arena):
        self.args, self.arena = args, arena
        self.cx, self.clang, self.tidy = [p.resolve(strict=True) for p in
                                        (args.cx, args.clang, args.tidy)]
        self.before = {str(p): sha(p) for p in (self.cx, self.clang, self.tidy)}
        self.old = args.old_cx.resolve(strict=True) if args.old_cx else None
        if self.old:
            self.before[str(self.old)] = sha(self.old)
        self.checks, self.responses, self.references = [], [], []
        self.validator = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / 'schema/automation.schema.json').read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validator = Draft202012Validator(schema)
        self.tools = arena / 'adapter tools'
        self.tools.mkdir()
        self.raw = arena / 'raw yaml'
        self.raw.mkdir()
        self.control = arena / 'adapter.json'
        wrapper = self.tools / 'clang-tidy'
        # Real positive cases copy the actual YAML without changing it. Other
        # modes are explicit synthetic protocol inputs derived from that YAML.
        wrapper.write_text('''#!/usr/bin/python3
from pathlib import Path
import json, os, re, subprocess, sys, time
control = json.loads(Path(%r).read_text())
result = subprocess.run([%r, *sys.argv[1:]], capture_output=True)
for arg in sys.argv:
    if not arg.startswith('--export-fixes='):
        continue
    exported = Path(arg.split('=', 1)[1])
    data = exported.read_text()
    record = {'mode': control['mode'], 'actual': data, 'argv': sys.argv[1:]}
    mode = control['mode']
    def quote(value):
        return "'" + value.replace("'", "''") + "'"
    if mode == 'absolute':
        data = re.sub(r'(?m)^(\\s+(?:-\\s+)?FilePath:)\\s+.*$',
                      lambda m: m[1] + ' ' + quote(sys.argv[-1]), data)
    elif mode == 'relative':
        database = Path(sys.argv[sys.argv.index('-p') + 1], 'compile_commands.json')
        records = json.loads(database.read_text())
        entry = next(row for row in records if Path(row['file']).resolve() == Path(sys.argv[-1]).resolve())
        relative = os.path.relpath(sys.argv[-1], entry['directory'])
        data = re.sub(r'(?m)^(\\s+(?:-\\s+)?FilePath:)\\s+.*$',
                      lambda m: m[1] + ' ' + quote(relative), data)
    elif mode == 'no-directory':
        data = re.sub(r'(?m)^\\s+BuildDirectory:.*\\n', '', data)
    elif mode == 'directory':
        data = re.sub(r'(?m)^(\\s+BuildDirectory:)\\s+.*$',
                      lambda m: m[1] + ' ' + quote(control['value']), data)
    elif mode == 'replacement-path':
        data = re.sub(r'(?m)^(\\s+- FilePath:)\\s+.*$',
                      lambda m: m[1] + ' ' + quote(control['value']), data)
    elif mode == 'diagnostic-offset':
        data = re.sub(r'(?m)^(\\s+FileOffset:)\\s+.*$',
                      lambda m: m[1] + ' ' + str(control['value']), data)
    elif mode == 'replacement-offset':
        data = re.sub(r'(?m)^(\\s+Offset:)\\s+.*$',
                      lambda m: m[1] + ' ' + str(control['value']), data)
    elif mode == 'verification-error':
        data = re.sub(r'(?m)^(\\s+ReplacementText:)\\s+.*$',
                      lambda m: m[1] + ' ' + quote(control['value']), data)
    record['delivered'] = data
    Path(%r, str(time.monotonic_ns()) + '.json').write_text(json.dumps(record))
    exported.write_text(data)
    if control.get('gate'):
        Path(control['ready']).write_text('actual clang-tidy has completed')
        end = time.monotonic() + 30
        while not Path(control['release']).exists():
            if time.monotonic() >= end:
                raise SystemExit('test adapter gate expired')
            time.sleep(.01)
sys.stdout.buffer.write(result.stdout)
sys.stderr.buffer.write(result.stderr)
raise SystemExit(result.returncode)
''' % (str(self.control), str(self.tidy), str(self.raw)), encoding='utf8')
        wrapper.chmod(0o755)
        self.clang_adapter = self.tools / 'clang++'
        # This executable stays byte-identical across both checks. Only the
        # explicit per-command control and trace files change. All invocations
        # delegate to the real Clang, including its actual verification result.
        self.clang_adapter.write_text('''#!/usr/bin/python3
from pathlib import Path
import json, subprocess, sys
control = json.loads(Path(%r).read_text())
source = Path(control['source'])
matched = '-fsyntax-only' in sys.argv and any(
    not arg.startswith('-') and Path(arg).name == source.name and
    (Path.cwd() / arg).resolve() == source.resolve() for arg in sys.argv[1:])
trace = Path(control['syntaxTrace'])
number = len(trace.read_text().splitlines()) + 1 if trace.exists() else 1
record = None
if matched:
    record = {'number': number, 'argv': sys.argv[1:], 'before': source.read_text()}
    if number == 2 and control['mode'] == 'verification-edit':
        source.write_text(record['before'] + control['editorMarker'])
result = subprocess.run([%r, *sys.argv[1:]], capture_output=True)
if record is not None:
    record.update(after=source.read_text(), exitCode=result.returncode)
    with trace.open('a') as output:
        output.write(json.dumps(record) + '\\n')
sys.stdout.buffer.write(result.stdout)
sys.stderr.buffer.write(result.stderr)
raise SystemExit(result.returncode)
''' % (str(self.control), str(self.clang)), encoding='utf8')
        self.clang_adapter.chmod(0o755)
        self.before[str(self.clang_adapter)] = sha(self.clang_adapter)
        self.env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        self.env.update(CX_CXX=str(self.clang), HOME=str(arena), NO_COLOR='1',
                        XDG_CONFIG_HOME=str(arena / 'config'), XDG_CACHE_HOME=str(arena / 'cache'),
                        CX_SDK_STORE=str(arena / 'sdk'), CX_TARGET_STORE=str(arena / 'targets'),
                        PATH=str(self.tools) + os.pathsep + os.environ.get('PATH', '/usr/bin:/bin'))

    def check(self, passed, label, detail=None):
        if not passed:
            raise AssertionError((label, detail))
        self.checks.append(label)

    def project(self, name, filename='main.cpp'):
        root = self.arena / name
        root.mkdir()
        (root / 'cx.toml').write_text(
            '[package]\nname="lint_paths"\ncpp=23\n[safety]\nmode="legacy"\n'
            '[native]\nkind="app"\nsources=[' + json.dumps(filename, ensure_ascii=False) + ']\n', encoding='utf8')
        source = root / filename
        source.parent.mkdir(exist_ok=True, parents=True)
        source.write_text(SOURCE, encoding='utf8')
        return root, source

    def run(self, root, *, apply=False, mode='real', value=None, status=0, workspace=False,
            binary=None, change=None, verify_source=None, editor_marker=None):
        index = len(self.responses)
        control = {'mode': mode, 'value': value}
        env = self.env
        if verify_source:
            control.update(source=str(verify_source), syntaxTrace=str(self.arena / f'syntax-{index}.jsonl'),
                           editorMarker=editor_marker)
            env = dict(self.env, CX_CXX=str(self.clang_adapter))
        if change:
            control.update(gate=True, ready=str(self.arena / f'ready-{index}'),
                           release=str(self.arena / f'release-{index}'))
        self.control.write_text(json.dumps(control), encoding='utf8')
        command = [binary or self.cx, 'fix', '--apply' if apply else '--preview',
                   '--checks=-*,modernize-use-nullptr', '-j1', '--offline', '--json']
        if workspace:
            command.append('--workspace')
        if change:
            child = subprocess.Popen(list(map(str, command)), cwd=root, env=env,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                end = time.monotonic() + 60
                while not Path(control['ready']).exists():
                    if child.poll() is not None:
                        out, err = child.communicate()
                        raise RuntimeError((command, child.returncode, out, err))
                    if time.monotonic() > end:
                        raise RuntimeError('clang-tidy did not reach its gate')
                    time.sleep(.01)
                change()
                Path(control['release']).write_text('continue')
                out, err = child.communicate(timeout=120)
            finally:
                if child.poll() is None:
                    child.kill()
                    child.communicate()
            code = child.returncode
        else:
            child = subprocess.run(list(map(str, command)), cwd=root, env=env,
                                   capture_output=True, timeout=180)
            out, err, code = child.stdout, child.stderr, child.returncode
        data = json.loads(out)
        self.responses.append({'argv': list(map(str, command)), 'mode': mode,
                               'synthetic': mode != 'real', 'exitCode': code, 'response': data})
        if verify_source:
            self.responses[-1]['clangAdapter'] = str(self.clang_adapter)
            self.responses[-1]['syntaxTrace'] = [json.loads(line) for line in
                                                Path(control['syntaxTrace']).read_text().splitlines()]
        self.check(code == status, f'command {index} status', (command, code, data, err[-800:]))
        if self.validator:
            self.validator.validate(data)
        return data

    def suggestions(self, report, paths):
        rows = report['diagnostics']
        self.check(len(rows) == 2 * len(paths), 'all real suggestions retained', rows)
        self.check({row['path'] for row in rows} == set(paths), 'source paths are unambiguous', rows)
        for path in paths:
            subset = [row for row in rows if row['path'] == path]
            self.check([row['column'] for row in subset] == [23, 38] and
                       all(row['line'] == 1 and len(row['fixes']) == 1 and
                           row['fixes'][0]['FilePath'] == path for row in subset),
                       'captured bytes locate both repairs ' + path, subset)

    def reference(self, label):
        folder = self.arena / ('direct reference ' + label)
        folder.mkdir()
        file = folder / 'main.cpp'
        file.write_text(SOURCE)
        command = [self.tidy, '--config={}', '--quiet', '--checks=-*,modernize-use-nullptr',
                   '--fix', file, '--', '-std=c++23']
        run = subprocess.run(list(map(str, command)), cwd=folder, env=self.env, capture_output=True, timeout=60)
        self.check(run.returncode == 0 and file.read_text() == FIXED,
                   'independent real clang-tidy reference ' + label, run.stderr)
        self.references.append({'argv': list(map(str, command)), 'exitCode': run.returncode,
                                'after': file.read_text(), 'sha256': sha(file)})
        return file.read_bytes()

    def exercise(self):
        expected = self.reference('simple')
        root, file = self.project('real positive')
        if self.old:
            for apply in (False, True):
                old = self.run(root, apply=apply, binary=self.old)
                self.check(old['patch'] == '' and not old['applied'] and
                           all(not row['fixes'] for row in old['diagnostics']) and file.read_text() == SOURCE,
                           'old main reproduces dropped real repairs', old)
        preview = self.run(root)
        self.suggestions(preview, ['main.cpp'])
        self.check('nullptr' in preview['patch'] and not preview['applied'] and file.read_text() == SOURCE,
                   'real preview preserves source')
        applied = self.run(root, apply=True)
        self.suggestions(applied, ['main.cpp'])
        self.check(applied['applied'] and file.read_bytes() == expected, 'real repaired source equals direct tool')
        print('Passed actual clang-tidy, direct reference and old-main contrast', flush=True)

        root = self.arena / 'default project'
        (root / 'src').mkdir(parents=True)
        (root / 'cx.toml').write_text('[package]\nname="default_lint"\ncpp=23\n[safety]\nmode="legacy"\n')
        file = root / 'src/main.cpp'
        file.write_text(SOURCE)
        preview = self.run(root)
        self.suggestions(preview, ['src/main.cpp'])
        relative = self.run(root, mode='relative')
        self.suggestions(relative, ['src/main.cpp'])
        result = self.run(root, apply=True)
        self.check(result['applied'] and file.read_bytes() == expected,
                   'default module-style build may report its captured .cx BuildDirectory')

        root = self.arena / 'workspace same name'
        root.mkdir()
        (root / 'cx.toml').write_text('[workspace]\ndefault="one"\n[workspace.members]\none="member one"\ntwo="成员 二"\n')
        paths = ['member one/main.cpp', '成员 二/main.cpp']
        for package, name in zip(('one', 'two'), ('member one', '成员 二')):
            folder, _ = self.project('workspace staging ' + name)
            manifest = folder / 'cx.toml'
            text = manifest.read_text().replace('name="lint_paths"', f'name="{package}"')
            text = text.replace('sources=["main.cpp"]', 'sources=[' +
                                json.dumps(name + '/main.cpp', ensure_ascii=False) + ']')
            manifest.write_text(text.replace('[native]\n', '[native]\ndirectory=' +
                                             json.dumps(name, ensure_ascii=False) + '\n'))
            folder.rename(root / name)
        preview = self.run(root, workspace=True)
        self.suggestions(preview, paths)
        result = self.run(root, apply=True, workspace=True)
        self.check(result['applied'] and all((root / path).read_bytes() == expected for path in paths),
                   'two same-name workspace files use their own BuildDirectory')

        root, file = self.project('Unicode filename', '源码 有空格.cpp')
        result = self.run(root, apply=True)
        self.suggestions(result, [file.name])
        self.check(file.read_bytes() == expected, 'real Unicode and space filename fixed')
        print('Passed real workspace and Unicode paths', flush=True)
        for mode in ('absolute', 'no-directory'):
            root, file = self.project('protocol ' + mode)
            result = self.run(root, mode=mode)
            self.suggestions(result, ['main.cpp'])
            self.check(not result['applied'] and file.read_text() == SOURCE, mode + ' preview remains read only')

        outside = self.arena / 'outside.cpp'
        outside.write_text(SOURCE)
        for mode in ('outside', 'symlink', 'symlink-before-parent'):
            root, file = self.project('refuse ' + mode)
            replacement = str(outside)
            if mode == 'symlink':
                (root / 'alias.cpp').symlink_to(outside)
                replacement = 'alias.cpp'
            elif mode == 'symlink-before-parent':
                (root / 'alias').symlink_to(self.arena, target_is_directory=True)
                replacement = 'alias/../main.cpp'
            result = self.run(root, mode='replacement-path', value=replacement, apply=True)
            self.check(not result['applied'] and not result['patch'] and
                       all(not row['fixes'] for row in result['diagnostics']) and
                       file.read_text() == SOURCE and outside.read_text() == SOURCE,
                       'unselected replacement is not accepted or written ' + mode, result)
        for label in ('outside', 'unselected-inside'):
            root, file = self.project('unexpected directory ' + label)
            directory = self.arena
            if label == 'unselected-inside':
                directory = root / 'unused'
                directory.mkdir()
            result = self.run(root, mode='directory', value=str(directory), status=1, apply=True)
            self.check(result['error']['code'] == 'lint' and file.read_text() == SOURCE,
                       'BuildDirectory cannot authorize a new invocation ' + label)

        for mode, value, code in [('diagnostic-offset', 999999, 'lint'),
                                  ('diagnostic-offset', -1, 'lint'),
                                  ('replacement-offset', 999999, 'fix')]:
            root, file = self.project('offset ' + mode + str(value))
            result = self.run(root, mode=mode, value=value, apply=True, status=1)
            self.check(result['error']['code'] == code and file.read_text() == SOURCE,
                       'invalid offset cannot edit source ' + mode + str(value))
        root, file = self.project('newline location')
        result = self.run(root, mode='diagnostic-offset', value=len(SOURCE.encode()) - 1)
        self.check(all(row['line'] == 1 and row['column'] == len(SOURCE.encode()) for row in result['diagnostics']),
                   'a diagnostic on the newline never has column zero')

        for label in ('changed', 'same-size-restored-mtime', 'linked-source'):
            root, file = self.project('stale ' + label)
            edited = SOURCE.replace(' == ', ' != ')
            stamp = file.stat()
            def change():
                if label == 'linked-source':
                    file.unlink()
                    file.symlink_to(outside)
                else:
                    file.write_text(edited)
                    if label == 'same-size-restored-mtime':
                        os.utime(file, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
            result = self.run(root, apply=True, change=change, status=1)
            self.check(result['error']['code'] == 'fix' and outside.read_text() == SOURCE and
                       (file.is_symlink() if label == 'linked-source' else file.read_text() == edited),
                       'stale analysis never overwrites the editor or symlink ' + label)

        root, file = self.project('verification compile failure')
        invalid = SOURCE.replace(' = 0', ' = (').replace(' == 0', ' == (')
        result = self.run(root, apply=True, mode='verification-error', value='(',
                          verify_source=file, status=1)
        trace = self.responses[-1]['syntaxTrace']
        self.check(len(trace) == 2 and trace[0]['before'] == SOURCE and trace[0]['exitCode'] == 0 and
                   trace[1]['before'] == invalid and trace[1]['exitCode'] != 0,
                   'apply wrote the invalid candidate before real verification failed', trace)
        self.check(result['error']['code'] == 'fix' and 'rebuild failed' in result['error']['message'] and
                   file.read_text() == SOURCE,
                   'failed candidate compilation rolls written source back to its original bytes', result)

        root, file = self.project('editor during verification')
        marker = '// editor changed the applied candidate during verification\n'
        result = self.run(root, apply=True, mode='verification-edit', verify_source=file,
                          editor_marker=marker, status=1)
        trace = self.responses[-1]['syntaxTrace']
        self.check(len(trace) == 2 and trace[0]['before'] == SOURCE and trace[0]['exitCode'] == 0 and
                   trace[1]['before'] == FIXED and trace[1]['after'] == FIXED + marker and
                   trace[1]['exitCode'] == 0,
                   'stable Clang adapter edits only the second real syntax verification', trace)
        self.check(result['error']['code'] == 'fix' and file.read_text() == FIXED + marker,
                   'verification-time editor bytes survive rollback instead of restoring the old source', result)
        self.check(all(sha(Path(file)) == digest for file, digest in self.before.items()),
                   'CX and real LLVM tools remain unchanged')
        return {'format': 'cx-lint-path-tests/1', 'ok': True, 'checks': self.checks,
                'commands': len(self.responses), 'responses': self.responses,
                'schemaValidated': bool(self.validator), 'toolsSha256': self.before,
                'clangVersion': subprocess.run([self.clang, '--version'], capture_output=True, check=True).stdout.decode(),
                'tidyVersion': subprocess.run([self.tidy, '--version'], capture_output=True, check=True).stdout.decode(),
                'directReferences': self.references,
                'yaml': [json.loads(file.read_bytes()) for file in sorted(self.raw.glob('*.json'))],
                'scope': 'Linux temp projects; actual LLVM positives and explicitly synthetic YAML boundary cases; no arbitrary header editing'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, required=True)
    parser.add_argument('--old-cx', type=Path)
    parser.add_argument('--clang', type=Path, default=Path('/usr/bin/clang++'))
    parser.add_argument('--tidy', type=Path, default=Path('/usr/bin/clang-tidy'))
    parser.add_argument('--tmp', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--validate', action='store_true')
    args = parser.parse_args()
    if sys.platform != 'linux':
        parser.error('this path and adapter regression currently requires Linux')
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix='CX tidy paths ') as temporary:
        suite = Suite(args, Path(temporary))
        try:
            report = suite.exercise()
        except Exception as error:
            if args.out:
                failure = {'format': 'cx-lint-path-tests/1', 'ok': False, 'error': str(error),
                           'checks': suite.checks, 'responses': suite.responses,
                           'yaml': [json.loads(file.read_bytes()) for file in sorted(suite.raw.glob('*.json'))]}
                args.out.write_text(json.dumps(failure, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
            raise
    if args.out:
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(f"Passed {len(report['checks'])} lint path checks, {report['commands']} commands")


if __name__ == '__main__':
    main()
