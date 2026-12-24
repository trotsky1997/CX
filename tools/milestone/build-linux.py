#!/usr/bin/env python3
"""Build the standalone CX m1 lint tool and CXC REPL without configuring CMake."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import tempfile


LINT_SOURCES = [
    'src/cxlint_main.cpp', 'src/cxlint_fact_import.cpp', 'src/cxlint_analyzer_report_import.cpp',
    'src/cxlint_local_reference_origin.cpp', 'src/cxlint_nodiscard_contract.cpp',
    'src/cxlint_rule_scope_filters.cpp', 'src/cxlint_lowir_region_rules.cpp',
    'src/cxlint_return_pointer_origin.cpp', 'src/cxlint_noexcept_facts.cpp',
    'src/cxlint_resource_escape_facts.cpp', 'src/cxlint.cpp', 'src/cxlint_lexer.cpp',
    'src/cxlint_style.cpp', 'src/cxlint_arithmetic.cpp', 'src/cxlint_control.cpp',
    'src/cxlint_local.cpp', 'src/cxlint_edits.cpp', 'src/cxlint_typed_rules.cpp',
    'src/cxlint_lifetime_rules.cpp', 'src/path_conversion.cpp',
]


def run(arguments):
    subprocess.run([str(arg) for arg in arguments], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument('--cxc', type=Path, help='CXC working tree; defaults to sibling CXC')
    parser.add_argument('--out', type=Path, help='output directory; defaults to CX/build/m1')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--test', action='store_true', help='run the two focused CLI test sources')
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    cx = args.cx.resolve()
    cxc = (args.cxc or cx.parent / 'CXC').resolve()
    output = (args.out or cx / 'build' / 'm1').resolve()
    output.mkdir(parents=True, exist_ok=True)
    cxx = os.environ.get('CXX', 'c++')
    common = [cxx, '-std=c++23', '-O0', '-g0', '-pthread', '-ffunction-sections', '-fdata-sections']

    lint = output / 'cxlint'
    run([*common, '-I' + str(cx / 'src'), '-I' + str(cx / 'support'),
         '-I' + str(cx / 'third_party/include'), *[cx / source for source in LINT_SOURCES],
         '-Wl,--gc-sections', '-o', lint])

    sources = json.loads((Path(__file__).parent / 'cxc-runtime-sources.json').read_text(encoding='utf-8'))
    with tempfile.TemporaryDirectory(prefix='cxc-m1-', dir=output) as directory:
        stage = Path(directory)
        objects = [stage / f'{index:04d}.o' for index in range(len(sources))]

        def compile_one(item):
            source, target = item
            run([*common, '-D_FILE_OFFSET_BITS=64', '-I' + str(cxc / 'dev/src'),
                 '-c', cxc / source, '-o', target])

        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            list(pool.map(compile_one, zip(sources, objects)))
        library = stage / 'libcxc-runtime.a'
        run(['ar', 'rcs', library, *objects])
        run([*common, '-D_FILE_OFFSET_BITS=64', '-I' + str(cxc / 'dev/src'),
             cxc / 'dev/src/interpreter/repl_main.cpp', '-Wl,--gc-sections', library,
             '-ldl', '-o', output / 'cxc-repl'])
    if args.test:
        run(['python3', cx / 'tests/cxlint_standalone_cli.py', '--cxlint', lint])
        run(['python3', cxc / 'dev/tests/repl_raw_string_cli.py', '--repl', output / 'cxc-repl'])
    print('Built', lint, 'and', output / 'cxc-repl')


if __name__ == '__main__':
    main()
