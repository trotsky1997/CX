#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--unit',type=Path,required=True);p.add_argument('--gxx',default='g++');p.add_argument('--hosted-cxc',action='store_true');p.add_argument('--executor');p.add_argument('--capability-reader',type=Path);p.add_argument('--native-cxc',type=Path);args=p.parse_args()
with tempfile.TemporaryDirectory() as t:
    root=Path(t)
    if args.hosted_cxc:
        assert args.capability_reader and args.native_cxc
        cap=subprocess.run([args.gxx,'capabilities','--backend=gcc','--json'],cwd=root,capture_output=True,check=True)
        subprocess.run([args.capability_reader.resolve(),'--capabilities'],input=cap.stdout,check=True)
        native=subprocess.run([args.native_cxc.resolve(),'capabilities','--backend=native','--json'],cwd=root,capture_output=True,check=True)
        assert subprocess.run([args.capability_reader.resolve(),'--capabilities'],input=native.stdout).returncode==1
    for name,mod,value in [('first','a',3),('second','b',5)]:
        (root/(name+'.cppm')).write_text('export module sample.'+mod+';\nstatic int local(){return '+str(value)+';}\nexport int '+mod+'(){return local();}\n')
    proc=subprocess.Popen([args.unit.resolve(),root,*(["hosted"] if args.hosted_cxc else [])],cwd=root,text=True,stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    cmd=json.loads(proc.stdout.readline());assert cmd[-3:]==['-c',str(root/'first.cppm'),str(root/'second.cppm')]
    run=subprocess.run([args.gxx,*cmd],cwd=root,capture_output=True,text=True)
    out,_=proc.communicate('ok\n' if run.returncode==0 and not run.stderr else 'error\n',timeout=30)
    assert run.returncode==0 and proc.returncode==0,(run.stderr,out)
    for f in ('gcm.cache/sample.a.gcm','gcm.cache/sample.b.gcm','obj-first.o','obj-second.o'):assert (root/f).is_file()
    (root/'main.cpp').write_text('import sample.a;\nimport sample.b;\nint main(){return a()+b()==8?0:1;}\n')
    flags=['--backend=gcc','-std=c++23','-fmodules'] if args.hosted_cxc else ['-std=c++20','-fmodules-ts']
    subprocess.run([args.gxx,*flags,'main.cpp','obj-first.o','obj-second.o','-o','program'],cwd=root,check=True)
    subprocess.run([*([args.executor] if args.executor else []),root/'program'],cwd=root,check=True)
    print('One GNU compile invocation; two distinct BMI+object pairs; duplicate internal names legal; linked consumer PASS.')
