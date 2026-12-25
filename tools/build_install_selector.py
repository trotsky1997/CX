#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the private Windows installer selector as a real CX/CXC C++29 project."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
PROFILE = ['-std=c++29', '-fmodules', '-freflection', '-fcontracts',
           '-fcontract-evaluation-semantic=enforce', '-fpattern-matching']


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def require(ok, message):
    if not ok:
        raise ValueError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, required=True)
    parser.add_argument('--cxc', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True, help='new retained build workspace')
    args = parser.parse_args()
    require(os.name == 'nt', 'build the native selector on Windows')
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    out = args.out.resolve()
    require(not out.exists() and not args.out.is_symlink(), 'choose a new build workspace')
    sdk = cxc.parents[1]
    require(cxc == sdk / 'bin/cxc.exe', 'choose the native CXC driver inside its SDK')
    inspect = runpy.run_path(str(ROOT / 'tools/cxc_sdk.py'))['inspect']
    compiler = inspect(sdk, 'windows')
    sdk_manifest = sdk / 'share/cxc/sdk.json'
    sdk_data = json.loads(sdk_manifest.read_bytes())
    frontend = sdk / sdk_data['frontend']
    sources = {'cx.toml': ROOT / 'install/selector.cx.toml',
               'src/install_selector.cpp': ROOT / 'tools/install_selector.cpp',
               'src/install_selector_plan.hpp': ROOT / 'tools/install_selector_plan.hpp',
               'windows.manifest': ROOT / 'src/windows.manifest'}
    inputs = {name: {'path': str(path), 'sha256': sha(path)} for name, path in sources.items()}
    producers = {name: {'path': str(path), 'sha256': sha(path)} for name, path in
                 (('cx', cx), ('cxc', cxc), ('frontend', frontend), ('sdkManifest', sdk_manifest))}
    out.mkdir(parents=True)
    for name, path in sources.items():
        target = out / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('CX_', 'CXC_'))}
    for key in ('COMPILER_PATH', 'GCC_EXEC_PREFIX', 'CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'LIBRARY_PATH'):
        env.pop(key, None)
    env.update(CX_CXC=str(cxc), SOURCE_DATE_EPOCH='1797120000', TZ='UTC', NO_COLOR='1')
    command = [str(cx), 'build', '--release', '--compiler', 'cxc', '--offline', '--rebuild', '--json', '-j1']
    child = subprocess.run(command, cwd=out, env=env, capture_output=True, text=True, encoding='utf-8')
    record = dict(format='cx.install-selector.build/1', command=command, exitCode=child.returncode,
                  inputs=inputs, producers=producers, compiler=compiler, profile=PROFILE,
                  stdout=child.stdout, stderr=child.stderr, accepted=False)
    report = out / 'build-receipt.json'
    report.write_text(json.dumps(record, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    require(child.returncode == 0, 'CX selector build failed; see ' + str(report))
    info = json.loads(child.stdout)
    require(info['compiler']['family'] == 'cxc' and info['compiler']['engine'] == 'gcc'
            and info['compiler']['driverSha256'] == producers['cxc']['sha256']
            and info['compiler']['frontendSha256'] == producers['frontend']['sha256'], 'wrong selector compiler')
    units = info['units']
    require(info['compiled'] == 1 and info['cached'] == 0 and len(units) == 1, 'selector did not compile cleanly')
    unit = units[0]
    argv = unit['arguments']
    require(not unit['cached'] and unit['label'] == 'src/install_selector.cpp'
            and unit['sourceSha256'] == inputs['src/install_selector.cpp']['sha256']
            and [arg for arg in argv if arg.startswith('-std=')] == [PROFILE[0]]
            and all(flag in argv for flag in PROFILE) and Path(argv[0]).samefile(cxc), 'wrong selector compilation')
    outputs = list(info['outputs'].values())
    require(len(outputs) == 1, 'unexpected selector products')
    program = Path(outputs[0]).resolve(strict=True)
    require(program.is_relative_to(out) and program.name == 'cx-select.exe'
            and program.read_bytes()[:2] == b'MZ', 'wrong selector product')
    for name, value in inputs.items():
        require(sha(Path(value['path'])) == value['sha256'] == sha(out / name), 'selector source changed')
    for value in producers.values():
        require(sha(Path(value['path'])) == value['sha256'], 'selector producer changed')
    record.update(accepted=True, product={'path': str(program), 'sha256': sha(program)},
                  object={'path': unit['object'], 'sha256': sha(Path(unit['object']))}, build=info)
    report.write_text(json.dumps(record, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    print(json.dumps({k: record[k] for k in ('format', 'accepted', 'product')}, ensure_ascii=False))


if __name__ == '__main__':
    main()
