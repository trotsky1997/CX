#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay scenario handoffs and gate concurrent sample edits without sleep races.

The sender and receivers use separate project and compiler invocation roots,
all forwarding to one explicitly supplied, unchanged CXC backend. This is a
same-host handoff test, not evidence of a second machine or compiler build.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SAMPLE = 'samples/private.dat'
SOURCE = '''module;
#include <cstdio>
export module pixel;
export int sample() {
    auto file = std::fopen("samples/private.dat", "rb");
    if (!file) return -1;
    auto value = std::fgetc(file);
    std::fclose(file);
    return value + 1;
}
'''
MANIFEST = '[package]\nname="pixel"\ncpp=23\nexports=["pixel"]\n[safety]\nmode="legacy"\n'


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


class Driver:
    def __init__(self, root, backend):
        root.mkdir(parents=True)
        self.executable = root / 'cxc'
        self.armed, self.ready, self.release, self.trace = [root / name for name in
                                                         ('armed', 'ready', 'release', 'trace')]
        # The gate starts only after preview has captured and staged its input
        # bytes. Every compiler invocation is forwarded without changing args.
        self.executable.write_text('''#!/usr/bin/python3
from pathlib import Path
import os, sys, time
armed, ready, release, trace = [Path(p) for p in %r]
with trace.open('a') as output:
    output.write('invoked\\n')
if armed.exists():
    ready.write_text('receiver snapshot is already staged')
    deadline = time.monotonic() + 30
    while not release.exists():
        if time.monotonic() > deadline:
            raise SystemExit('scenario handoff gate timed out')
        time.sleep(.01)
os.execv(%r, [%r, *sys.argv[1:]])
''' % ([str(p) for p in (self.armed, self.ready, self.release, self.trace)],
       str(backend), str(backend)), encoding='utf-8')
        self.executable.chmod(0o755)

    def calls(self):
        return self.trace.read_text() if self.trace.exists() else ''


class Suite:
    def __init__(self, args, arena):
        self.args, self.arena = args, arena
        self.cx, self.cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
        self.cx_digest, self.cxc_digest = sha(self.cx), sha(self.cxc)
        self.env = {k: v for k, v in os.environ.items() if not k.startswith('CX_')}
        self.env.update(HOME=str(arena), XDG_CONFIG_HOME=str(arena / 'config'),
                        XDG_CACHE_HOME=str(arena / 'cache'), NO_COLOR='1',
                        CX_SDK_STORE=str(arena / 'sdk'), CX_TARGET_STORE=str(arena / 'targets'))
        self.checks, self.observations = [], {}
        self.commands, self.schema_checks = 0, 0
        self.validator = None
        if args.samples:
            args.samples.mkdir(parents=True, exist_ok=True)
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / 'schema/automation.schema.json').read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validator = Draft202012Validator(schema)

    def check(self, condition, label, data=None):
        if not condition:
            raise RuntimeError((label, str(data)[:1800]))
        self.checks.append(label)

    def project(self, name, sample=None):
        project = self.arena / name
        (project / 'src').mkdir(parents=True)
        (project / 'cx.toml').write_text(MANIFEST)
        (project / 'src/pixel.cppm').write_text(SOURCE)
        if sample is not None:
            (project / 'samples').mkdir()
            (project / SAMPLE).write_bytes(sample)
        return project, Driver(self.arena / 'drivers' / name, self.cxc)

    def environment(self, driver):
        return dict(self.env, CX_CXC=str(driver.executable))

    def decoded(self, proc, out, err, label, expected):
        self.commands += 1
        try:
            data = json.loads(out)
        except ValueError as error:
            raise RuntimeError((label, proc.returncode, out[-1200:], err[-1200:])) from error
        if self.args.samples:
            (self.args.samples / f'{self.commands:03d}.json').write_bytes(out)
        if self.validator:
            error = next(self.validator.iter_errors(data), None)
            if error:
                raise RuntimeError((label, error.json_path, error.message[:1000]))
            self.schema_checks += 1
        if proc.returncode != expected:
            raise RuntimeError((label, expected, proc.returncode, data, err[-1000:]))
        return data

    def call(self, project, driver, *args, expected=0):
        proc = subprocess.run([self.cx, *map(str, args), '--offline', '-j', '1', '--json'],
                              cwd=project, env=self.environment(driver),
                              capture_output=True, timeout=90)
        return self.decoded(proc, proc.stdout, proc.stderr, args, expected)

    def receiver(self, name, packet, sample=None):
        project, driver = self.project(name, sample)
        imported = self.call(project, driver, "evidence", "scenario", 'import', packet, '--sha256', sha(packet))
        self.check(not imported['executed'] and not driver.calls(),
                   name + ': import does not execute the scenario or compiler')
        return project, driver

    def gated(self, name, packet, initial, mutation, *, reproduce=False):
        project, driver = self.receiver(name, packet, initial)
        driver.armed.write_text('hold the compiler after preview snapshot')
        args = ['scenario', 'verify', 'failure' if reproduce else 'passing',
                '--offline', '-j', '1', '--json']
        if reproduce:
            args += ['--reproduce']
        proc = subprocess.Popen([self.cx, *args], cwd=project, env=self.environment(driver),
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 30
            while not driver.ready.exists() and proc.poll() is None and time.monotonic() < deadline:
                time.sleep(.01)
            if not driver.ready.exists():
                out, err = proc.communicate(timeout=5)
                raise RuntimeError((name, 'compiler gate was not reached', proc.returncode,
                                    out[-1200:], err[-1200:]))
            mutation(project / SAMPLE)
            driver.release.write_text('resume')
            out, err = proc.communicate(timeout=90)
        finally:
            driver.release.touch()
            if proc.poll() is None:
                proc.kill()
                proc.communicate()
        # Keep the failing observation when running this test on a broken CX.
        data = json.loads(out)
        self.observations[name] = data
        self.check(proc.returncode == 1 and not data['ok'] and data.get('stale') is True and
                   not data.get('failureReproduced', False) and data['current']['actual'] == 66 and
                   SAMPLE in data.get('reason', ''), name + ': changed original sample denies success', data)
        return self.decoded(proc, out, err, name, 1)

    def run(self):
        sender, driver = self.project('sender', b'A')
        packets = {}
        for name, expected, exit_code in [('passing', '66', 0), ('failure', '70', 1)]:
            value = self.call(sender, driver, "evidence", "scenario", 'pin', name, 'sample()', '--import', 'pixel',
                              '--input', SAMPLE, '--expect', expected, '--sandbox', expected=exit_code)
            self.check(value['actual'] == 66, name + ': sender observation')
            packets[name] = []
            for attached in (False, True):
                packet = self.arena / (name + ('-attached.json' if attached else '-private.json'))
                args = ['scenario', 'export', name, '--evidence', '--out', packet]
                if attached:
                    args += ['--attach', SAMPLE]
                self.call(sender, driver, *args)
                exchange = json.loads(packet.read_bytes())
                self.check(set(exchange['attachments']) == ({SAMPLE} if attached else set()),
                           name + ': only explicitly attached data is distributed')
                packets[name].append(packet)
        # The original source/sample path is gone before any receiver executes.
        sender.rename(self.arena / 'offline-sender')
        project, drv = self.receiver('missing-private-sample', packets['passing'][0])
        before = drv.calls()
        missing = self.call(project, drv, "evidence", "scenario", 'verify', 'passing', expected=1)
        self.observations['missing'] = missing
        self.check(not missing['ok'] and missing['status'] == 'not-run' and missing['current'] is None
                   and missing['inputs'][SAMPLE] == 'missing' and drv.calls() == before,
                   'missing private sample prevents compilation and observation', missing)
        for name, reproduce in [('passing', False), ('failure', True)]:
            project, drv = self.receiver(name + '-attached-receiver', packets[name][1])
            args = ['scenario', 'verify', name]
            if reproduce:
                args += ['--reproduce']
            result = self.call(project, drv, *args)
            self.observations[name + '-attached'] = result
            self.check(result['ok'] and not result['stale'] and result['inputs'][SAMPLE] == 'attached'
                       and result['current']['actual'] == 66 and not (project / SAMPLE).exists(),
                       name + ': attachment replays in an independent project and invocation root', result)
            if reproduce:
                self.check(result['failureReproduced'], 'unchanged imported failure is reproduced')
        project, drv = self.receiver('matching-workspace', packets['passing'][0], b'A')
        result = self.call(project, drv, "evidence", "scenario", 'verify', 'passing')
        self.check(result['ok'] and not result['stale'] and result['inputs'][SAMPLE] == 'workspace',
                   'unchanged receiver sample remains usable')
        project, drv = self.receiver('wrong-workspace', packets['passing'][1], b'B')
        before = drv.calls()
        result = self.call(project, drv, "evidence", "scenario", 'verify', 'passing', expected=1)
        self.check(result['status'] == 'not-run' and result['inputs'][SAMPLE] == 'mismatch'
                   and drv.calls() == before, 'an attachment cannot hide a different local sample', result)
        project, drv = self.receiver('non-regular-workspace', packets['passing'][1])
        (project / SAMPLE).mkdir(parents=True)
        before = drv.calls()
        result = self.call(project, drv, "evidence", "scenario", 'verify', 'passing', expected=1)
        self.check(result['status'] == 'not-run' and result['current'] is None and
                   result['inputs'][SAMPLE] == 'mismatch' and drv.calls() == before,
                   'an attachment cannot hide an existing non-regular sample', result)

        self.gated('changed-content', packets['passing'][0], b'A', lambda f: f.write_bytes(b'B'))

        def same_metadata(file):
            info = file.stat()
            file.write_bytes(b'B')
            os.utime(file, ns=(info.st_atime_ns, info.st_mtime_ns))
            self.check(file.stat().st_size == info.st_size and
                       file.stat().st_mtime_ns == info.st_mtime_ns,
                       'replacement keeps the original size and modification timestamp')

        self.gated('same-size-restored-mtime', packets['passing'][0], b'A', same_metadata)
        self.gated('deleted-private-sample', packets['failure'][0], b'A',
                   lambda f: f.unlink(), reproduce=True)

        def replace_with_directory(file):
            file.unlink()
            file.mkdir()

        self.gated('sample-replaced-by-directory', packets['passing'][0], b'A', replace_with_directory)

        def appear(file, content):
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(content)

        self.gated('new-mismatched-sample', packets['passing'][1], None, lambda f: appear(f, b'B'))
        self.gated('new-matching-sample', packets['passing'][1], None, lambda f: appear(f, b'A'))
        self.check(sha(self.cx) == self.cx_digest and sha(self.cxc) == self.cxc_digest,
                   'CX and the supplied CXC backend stay unchanged')

    def report(self, ok, error=None):
        return dict(format='cx.scenario-handoff-tests/1', ok=ok, error=error,
                    commands=self.commands, schemaChecks=self.schema_checks, checks=self.checks,
                    cxSha256=self.cx_digest, cxcSha256=self.cxc_digest,
                    scope='Independent local projects and invocation roots sharing one fixed CXC backend',
                    observations=self.observations)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, required=True)
    parser.add_argument('--cxc', type=Path, required=True)
    parser.add_argument('--work', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--validate', action='store_true')
    parser.add_argument('--samples', type=Path, help='Save raw CX responses for independent schema checks')
    args = parser.parse_args()
    if sys.platform != 'linux':
        parser.error('this gate harness requires a native Linux CXC backend')
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='CX scenario handoff ', dir=args.work) as scratch:
        suite = Suite(args, Path(scratch).resolve())
        try:
            suite.run()
        except Exception as error:
            if args.out:
                args.out.parent.mkdir(parents=True, exist_ok=True)
                args.out.write_text(json.dumps(suite.report(False, str(error)), indent=2) + '\n')
            raise
        result = suite.report(True)
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps(result, indent=2) + '\n')
        print(f'Passed {len(suite.checks)} handoff checks over {suite.commands} commands; '
              f'{suite.schema_checks} schema checks')


if __name__ == '__main__':
    main()
