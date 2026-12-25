#!/usr/bin/env python3
"""Run the exact bilingual application resources recipe with a real CX."""
import argparse
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest

MANUAL = Path(__file__).resolve().parents[1] / 'manual'

class ResourceGuide(unittest.TestCase):
    def test_both_authored_examples(self):
        for prefix in ('', 'zh/'):
            with self.subTest(locale=prefix or 'en'), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                page = (MANUAL / (prefix + 'resource-refresh.mdx')).read_text()
                for file, code in re.findall(r'^```(?:toml|cpp|text) ([\w./-]+)\n(.*?)^```$', page, re.M | re.S):
                    self.assertIn(file, ('cx.toml', 'main.cpp', 'assets/theme.txt'))
                    path = root / file
                    path.parent.mkdir(exist_ok=True, parents=True)
                    path.write_text(code)
                block, = re.findall(r'^```sh build\n(.*?)^```$', page, re.M | re.S)
                commands = [shlex.split(line) for line in block.splitlines()]
                self.assertEqual(commands, [['cx','lock','--offline','--json'],['cx','build','--locked','--offline','--json']])
                def cx(command, status=0):
                    p = subprocess.run([CX, *command[1:]], cwd=root, capture_output=True, text=True, timeout=120)
                    self.assertEqual(p.returncode, status, p.stdout + p.stderr)
                    return json.loads(p.stdout)
                cx(commands[0]); report = cx(commands[1]); exe, = map(Path, report['outputs'].values())
                if not exe.is_absolute(): exe = root / exe
                def run(expected):
                    p = subprocess.run([str(exe)], cwd=root, text=True, capture_output=True, timeout=20, check=True)
                    self.assertEqual(p.stdout.strip(), expected)
                run('light')
                resource = root / 'assets/theme.txt'; resource.write_text('dark\n')
                second = cx(commands[1]); self.assertEqual(second['compiled'], 0); run('dark')
                resource.unlink(); failed = cx(commands[1], 1)
                self.assertEqual(failed['error']['code'], 'native-resource-stage'); run('dark')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, required=True)
    args = parser.parse_args(); CX = str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
