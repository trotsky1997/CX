#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the precise source-mode argv built by CX against real native CXC."""
import argparse,json,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--builder',type=Path,required=True);p.add_argument('--cxc',type=Path,required=True);a=p.parse_args()
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp);src=root/'user.cpp';src.write_text('int answer(int a,int b){return a*b;}\n')
    args=json.loads(subprocess.check_output([a.builder.resolve(),src],text=True))
    r=subprocess.run([a.cxc.resolve(),*args],cwd=root,capture_output=True,text=True)
    assert r.returncode==0,(args,r.stdout,r.stderr)
    data=json.loads(r.stdout);assert data['ok'] and data['value']==42,data
    assert set(root.iterdir())=={src}
    print('CX-generated argv -> real CXC interpret -> answer(6,7)=42; no compilation artifacts')
