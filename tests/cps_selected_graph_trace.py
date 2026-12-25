#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Drive candidate selection: first descriptor and actual selected default differ."""
import argparse,json,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--unit',type=Path);p.add_argument('--cx',type=Path);a=p.parse_args();assert a.unit or a.cx
with tempfile.TemporaryDirectory() as d:
    root=Path(d); paths=[]
    for name,version,comps,default in [('Root','1.0',{'app':{'type':'interface','link_requires':['Lib']}},'app'),
        ('Lib','1.0',{'wrong':{'type':'interface'}},'wrong'),('Lib','2.0',{'right':{'type':'interface'}},'right')]:
        parent=root/(name+version);parent.mkdir();f=parent/(name+'.cps');paths.append(f)
        doc={'cps_version':'0.15','name':name,'version':version,'prefix':str(parent),'components':comps,'default_components':[default]}
        if name=='Root':doc['requires']={'Lib':{'version':'2.0'}}
        f.write_text(json.dumps(doc))
    checks=[]
    if a.unit:checks.append([a.unit.resolve(),*paths])
    if a.cx:checks.append([a.cx.resolve(),'interop','cps','graph','--from',paths[0],'--package-file',paths[1],'--package-file',paths[2],'--json'])
    for cmd in checks:
        r=subprocess.run(cmd,cwd=root,capture_output=True,text=True);assert r.returncode==0,(r.stdout,r.stderr)
        g=json.loads(r.stdout);g=g.get('data',g)
        assert [(n['package'],n['component']) for n in g['nodes']]==[('Root','app'),('Lib','right')]
        assert g['roots']==[0] and g['nodes'][1]['descriptor']==str(paths[2])
        assert g['edges']==[{'from':0,'to':1,'kind':'link_requires','scope':['link','runtime']}]
        print('CPS selected Lib@2.0:right instead of first candidate; exact link/runtime edge PASS')
