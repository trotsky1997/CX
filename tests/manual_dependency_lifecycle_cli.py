#!/usr/bin/env python3
"""Acceptance of both exact authored local-only dependency lifecycle examples."""
import argparse
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import tomllib
import unittest

MANUAL = Path(__file__).resolve().parents[1] / 'manual'

class DependencyGuide(unittest.TestCase):
    def test_exact_bilingual_recipe(self):
        for prefix in ('', 'zh/'):
            with self.subTest(locale=prefix or 'en'), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp); caller = root/'caller'; caller.mkdir()
                page = (MANUAL/(prefix+'local-dependency-lifecycle.mdx')).read_text()
                for name, data in re.findall(r'^```toml ([\w./-]+)\n(.*?)^```$',page,re.M|re.S):
                    self.assertIn(name,('project/cx.toml','project/app/cx.toml','project/helper/cx.toml'))
                    p=root/name; p.parent.mkdir(parents=True,exist_ok=True);p.write_text(data)
                block, = re.findall(r'^```sh caller\n(.*?)^```$',page,re.M|re.S)
                commands=[shlex.split(line) for line in block.splitlines()]
                self.assertEqual([c[3] for c in commands],['lock','add','sync','pkg','remove','pkg'])
                lock=root/'project/cx.lock'; member=root/'project/app/cx.toml'
                def run(command):
                    p=subprocess.run([CX,*command[1:]],cwd=caller,text=True,capture_output=True,timeout=90)
                    self.assertEqual(p.returncode,0,p.stdout+p.stderr);return json.loads(p.stdout)
                run(commands[0]); run(commands[1]); added=lock.read_bytes()
                self.assertEqual(tomllib.loads(member.read_text())['dependencies']['helper'],'workspace')
                run(commands[2]); self.assertEqual(lock.read_bytes(),added)
                self.assertEqual(set(run(commands[3])['packages']),{'app','helper'})
                run(commands[4]); self.assertEqual(set(run(commands[5])['packages']),{'app'})
                self.assertNotIn('helper',tomllib.loads(member.read_text()).get('dependencies',{}))
                self.assertFalse((caller/'cx.lock').exists());self.assertFalse((caller/'.cx').exists())

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--cx',type=Path,required=True)
    args=parser.parse_args();CX=str(args.cx.resolve(strict=True));unittest.main(argv=[__file__])
