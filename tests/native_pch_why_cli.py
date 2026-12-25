#!/usr/bin/env python3
"""Actual CXC native header-unit rebuild reason and source selector."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class PrefixWhy(unittest.TestCase):
    def test_real_header_closure_change(self):
        with tempfile.TemporaryDirectory(prefix='cx-prefix-why-') as tmp:
            root = Path(tmp)
            def put(name, text):
                p = root / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(text)
                return p
            put('cx.toml', '''[package]
name="prefix-why"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="app"
modules=true
sources=["main.cpp","src/left.cpp","src/right.cpp"]
[[native.precompile]]
headers=["shared.hpp"]
sources=["src/left.cpp","src/right.cpp"]
''')
            header=put('shared.hpp','inline constexpr int option = 7;\n')
            put('src/left.cpp','int left(){return option;}\n')
            put('src/right.cpp','int right(){return option+1;}\n')
            put('main.cpp','#include <cstdio>\nint left(); int right(); int main(){std::printf("%d\\n",left()+right());}\n')
            def call(*args,status=0):
                p=subprocess.run([CX,*args,'--json','--offline'],cwd=root,capture_output=True,text=True,timeout=120)
                self.assertEqual(p.returncode,status,p.stdout+p.stderr)
                return json.loads(p.stdout)
            def execute(report, expected):
                exe=Path(report['outputs']['prefix-why'])
                if not exe.is_absolute():exe=root/exe
                p=subprocess.run([str(exe)],cwd=root,text=True,capture_output=True,check=True,timeout=20)
                self.assertEqual(p.stdout.strip(),expected)
            call('lock'); initial=call('build','--locked','-j2'); execute(initial,'15')
            self.assertTrue(initial['precompiledHeaders'])
            header.write_text('inline constexpr int option = 11;\n')
            changed=call('build','--locked','-j2'); execute(changed,'23')
            left, = [row for row in changed['units'] if Path(row['source']).name=='left.cpp']
            right, = [row for row in changed['units'] if Path(row['source']).name=='right.cpp']
            self.assertTrue(left['prefix']);self.assertEqual(left['prefix'],right['prefix'])
            result=call("pkg", "why",'rebuild',left['source'])
            unit,=result['units'];self.assertEqual(unit['source'],left['source'])
            cause=unit['cause'];self.assertIn('precompiled-header',cause['changed'])
            self.assertEqual(cause['upstreamPrefix'],'prefix/'+left['prefix'])
            again=call("pkg", "why",'rebuild',unit['id']);self.assertEqual(again['units'][0]['id'],unit['id'])
            self.assertEqual(call("pkg", "why",'rebuild','not-a-unit',status=1)['error']['code'],'why')

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--cx',type=Path,required=True)
    args,remaining=ap.parse_known_args();CX=str(args.cx.resolve());unittest.main(argv=[__file__,*remaining])
