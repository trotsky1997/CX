#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Focused offline user workflow for the Text/Buffer cxcore package increment."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', required=True, type=Path)
    parser.add_argument('--cxc', required=True, type=Path)
    parser.add_argument('--work', type=Path)
    args = parser.parse_args()
    work = args.work or Path(tempfile.mkdtemp(prefix='cx-core-owners-'))
    work.mkdir(parents=True, exist_ok=True)
    project = work / 'app'
    (project / 'src').mkdir(parents=True, exist_ok=False)
    (project / 'cx.toml').write_text(
        '[package]\nname = "core-owners"\nversion = "0.1.0"\ncpp = 29\n\n'
        '[toolchain]\ncompiler = "cxc"\nchannel = "preview"\n\n'
        '[requires]\nreflection = true\ncontracts = true\n'
        'proposals = ["P2688R7", "P2841R7", "P2996R13", "P3097R3"]\n\n'
        '[safety]\nmode = "strict"\n', encoding='utf-8', newline='\n')
    (project / 'src/main.cpp').write_text(
        'import cx.core;\n'
        'int main() {\n'
        '    auto raw = cx::Buffer::with_size(5);\n'
        '    auto text = cx::Text::from_utf8(raw.bytes());\n'
        '    if (!text || text->byte_size() != 5 || text->code_points() != 5) return 1;\n'
        '    auto view = text->view();\n'
        '    if (!view || view->byte_size() != 5) return 2;\n'
        '    auto cloned = raw.clone();\n'
        '    raw.resize(3);\n'
        '    return cloned.size() == 5 && raw.size() == 3 ? 0 : 3;\n'
        '}\n', encoding='utf-8', newline='\n')
    env = dict(os.environ)
    env.update(CX_CXC=str(args.cxc.resolve()), CX_MODULE_CACHE=str(work / 'modules'),
               CX_SDK_STORE=str(work / 'sdk-store'), CX_TARGET_STORE=str(work / 'targets'),
               NO_COLOR='1')
    calls = []
    for tail in [
        ['add', 'cxcore@0.3.0', '--index-dir', str(ROOT / 'cx-index'), '--offline'],
        ['lock', '--offline', '--index-dir', str(ROOT / 'cx-index')],
        ['build', '--locked', '--offline'],
        ['run', '--locked', '--offline'],
    ]:
        argv = [str(args.cx.resolve()), *tail, '--json']
        result = subprocess.run(argv, cwd=project, env=env, capture_output=True,
                                text=True, timeout=240)
        call = dict(argv=argv, returncode=result.returncode, stdout=result.stdout,
                    stderr=result.stderr)
        calls.append(call)
        report = dict(format='cx-core-owners-package/1', work=str(work),
                      calls=calls, ok=result.returncode == 0 and len(calls) == 4)
        (work / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        if result.returncode:
            raise RuntimeError(f'{tail[0]} failed: {result.stderr}\n{result.stdout}')
    lock = json.loads((project / 'cx.lock').read_text())
    assert '0.3.0' in json.dumps(lock), 'expected pinned cxcore 0.3.0'
    print(f'PASS offline cxcore 0.3 Text/Buffer strict C++29: {work / "report.json"}')


if __name__ == '__main__':
    main()
