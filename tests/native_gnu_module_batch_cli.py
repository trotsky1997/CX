#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CX scheduler with a GNU backend supporting -fmodules and P1689."""
import argparse,json,os,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--cx',type=Path,required=True);p.add_argument('--compiler',choices=('cxc','gcc'),default='gcc');args=p.parse_args();cx=args.cx.resolve(strict=True)
with tempfile.TemporaryDirectory() as d:
    root=Path(d)
    (root/'cx.toml').write_text(f"""[package]
name = "gnu-module-batch"
version = "0.1.0"
cpp = 23
[toolchain]
compiler = "{args.compiler}"
[native]
kind = "app"
modules = true
sources = ["main.cpp", "first.cppm", "second.cppm"]
[native.module-interfaces]
"first.cppm" = "PRIVATE"
"second.cppm" = "PRIVATE"
""")
    for file,mod,value in [('first','a',3),('second','b',5)]:
        (root/(file+'.cppm')).write_text('export module sample.'+mod+';\nstatic int local(){return '+str(value)+';}\nexport int '+mod+'(){return local();}\n')
    (root/'main.cpp').write_text('import sample.a;\nimport sample.b;\nint main(){return a()+b()==8?0:1;}\n')
    for cold in [True,False]:
        r=subprocess.run([cx,'build','--compiler',args.compiler,'--offline','-j2','--json'],cwd=root,env={**os.environ,'CX_MODULE_BATCH':'1'},capture_output=True,text=True,timeout=120)
        assert r.returncode==0,(r.stdout,r.stderr)
        report=json.loads(r.stdout);report=report.get('data',report);units={Path(u['source']).name:u for u in report['units'] if Path(u['source']).parent==root}
        x,y=units['first.cppm'],units['second.cppm'];assert x['object']!=y['object']
        if cold:
            assert x['moduleBatchInvocation'] and x['moduleBatchInvocation']==y['moduleBatchInvocation']
            assert all(u['compilerActions']==1 and u['reason']=='compiled independent module in GNU batch' for u in (x,y))
            assert units['main.cpp']['moduleBatchInvocation'] is None
        else:assert all(u['compilerActions']==0 and u['cached'] for u in units.values())
        subprocess.run([root/next(iter(report['outputs'].values()))],cwd=root,check=True)
