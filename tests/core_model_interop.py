#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Link real header and module consumers of the same Core/Model bridge entities."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc', required=True, type=Path)
    p.add_argument('--out', required=True, type=Path)
    p.add_argument('--work', type=Path)
    p.add_argument('--reuse-package-report', type=Path,
                   help='Reuse only hash-verified Core/Model/JSON providers from this exact SDK.')
    args = p.parse_args()
    cxc = args.cxc.resolve(strict=True)
    sdk = cxc.parent.parent
    frontend = next((sdk / 'libexec/gcc').glob('*/*/cc1plus*'))
    pins = {str(f): sha(f) for f in [cxc, frontend, sdk / 'share/cxc/sdk.json']}
    work = args.work or Path(tempfile.mkdtemp(prefix='cx-model-interop-'))
    work.mkdir(exist_ok=True, parents=True)
    assert not (work / 'gcm.cache').exists(), 'Use a fresh work directory.'
    work = work.resolve()
    env = os.environ.copy()
    env['LD_LIBRARY_PATH'] = str(sdk / 'lib64')
    flags = ['-std=c++29', '-fmodules', '-freflection', '-fcontracts',
             '-fcontract-evaluation-semantic=enforce', '-fpattern-matching',
             '-O0', '-fdiagnostics-color=never']
    includes = ['-I' + str(ROOT / 'support'),
                '-I' + str(ROOT / 'cx-index/sources/cx-model-0-2-0/src')]
    report = {'format': 'cx.core-model-interop/1', 'ok': False,
              'work': str(work), 'toolPins': pins, 'calls': [], 'reusedProviders': []}
    def save():
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    def run(argv):
        result = subprocess.run(argv, cwd=work, env=env, capture_output=True,
                                text=True, encoding='utf-8', timeout=120)
        report['calls'].append({'argv': argv, 'cwd': str(work), 'exit': result.returncode,
                                'stdout': result.stdout, 'stderr': result.stderr})
        save()
        print(Path(argv[0]).name, result.returncode, flush=True)
        assert result.returncode == 0, result.stderr
    providers = {
        'cx.core': ROOT / 'cx-index/sources/cxcore-0-6-0/src/cx.core.cppm',
        'cx.model': ROOT / 'cx-index/sources/cx-model-0-2-0/src/cx.model.cppm',
        'cx.json': sdk / 'include/c++/17.0.0/cx/json.cppm',
    }
    objects = []
    if args.reuse_package_report:
        old = json.loads(args.reuse_package_report.read_bytes())
        assert old['ok']
        assert all(old['toolPins'].get(path) == value for path, value in pins.items())
        old_units = {u['module']: u for u in old['actualUnits'] if u['module'] in providers}
        assert set(old_units) == set(providers)
        (work / 'gcm.cache').mkdir()
        for name, source in providers.items():
            unit = old_units[name]
            assert sha(source) == unit['sourceSha256'] == sha(Path(unit['source']))
            obj = Path(unit['object'])
            bmi = Path(unit['directory']) / 'gcm.cache' / (name + '.gcm')
            assert obj.is_file() and bmi.is_file()
            objects.append(str(obj))
            shutil.copyfile(bmi, work / 'gcm.cache' / bmi.name)
            report['reusedProviders'].append({'module': name, 'sourceSha256': sha(source),
                                              'object': str(obj), 'objectSha256': sha(obj),
                                              'bmiSha256': sha(bmi)})
    else:
        for name, source in providers.items():
            obj = work / (name + '.o')
            safety = [] if name == 'cx.json' else ['-fcx-safety=strict']
            run([str(cxc), *flags, *safety, '-x', 'c++', '-c', str(source), '-o', str(obj)])
            objects.append(str(obj))
    bridge = ROOT / 'cx-index/sources/cxcore-model-0-2-0/src/cx.core.model.cppm'
    source = ROOT / 'tests/core_model_interop.cpp'
    authored = [(bridge, [], 'bridge.o'),
                (source, ['-DCX_MODEL_HEADER_SIDE=1'], 'header.o'),
                (source, [], 'main.o')]
    report['sourcePins'] = {str(s): sha(s) for s in [bridge, source, ROOT / 'support/cx/core/model.hpp']}
    for source, extra, name in authored:
        obj = work / name
        run([str(cxc), *flags, '-fcx-safety=strict', *includes, *extra,
             '-x', 'c++', '-c', str(source), '-o', str(obj)])
        objects.append(str(obj))
    exe = work / ('interop.exe' if os.name == 'nt' else 'interop')
    run([str(cxc), *objects, '-o', str(exe)])
    run([str(exe)])
    assert all(sha(Path(path)) == value for path, value in pins.items())
    assert all(sha(Path(path)) == value for path, value in report['sourcePins'].items())
    report.update(ok=True, executableSha256=sha(exe),
                  authoredUnits=3, toolsAndSourcesUnchanged=True,
                  scope='C++29 Strict header/module mixed consumer with one codec identity ABI probe, Text validation, dump and schema. No compiler build or SDK matrix.')
    save()

if __name__ == '__main__':
    main()
