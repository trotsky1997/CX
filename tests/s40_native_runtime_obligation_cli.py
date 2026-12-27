#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CX explicit runtime-obligation transaction: fresh success and no publication on failure."""
import argparse,json,os,re,subprocess,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser();p.add_argument('--cx',type=Path,required=True)
    p.add_argument('--cxc',type=Path,required=True);p.add_argument('--fixture',type=Path,required=True)
    p.add_argument('--directory',type=Path,required=True);p.add_argument('--project',type=Path,required=True)
    a=p.parse_args();root=a.directory.resolve();root.mkdir(parents=True,exist_ok=False)
    project=a.project.resolve();project.mkdir(parents=True,exist_ok=False)
    cx=a.cx.resolve();cxc=a.cxc.resolve();env={**os.environ,'CX_CXC':str(cxc),'LC_ALL':'C','NO_COLOR':'1'}
    manifest=project/'cx.toml';source=project/'main.cpp'
    original='''[package]
name = "s40-runtime-obligation"
version = "0.1.0"
cpp = 23

[toolchain]
channel = "stable"
compiler = "cxc"

[native]
kind = "app"
modules = false
output = "witness"
sources = ["main.cpp"]
sdk-component = "freestanding-runtime"
runtime-obligations = "native-selected-runtime-obligations-v1"
'''
    good=(a.fixture/'role_main.cpp').read_bytes()
    manifest.write_text(original);source.write_bytes(good)
    actions={}
    def act(label,command,expect):
        argv=[cx,command,'--mode','strict-program','--offline','-j1']
        if command=='build' or expect!=42:argv+=['--json']
        before=time.monotonic_ns()
        with (root/(label+'.stdout')).open('wb') as out,(root/(label+'.stderr')).open('wb') as err:
            q=subprocess.run(['strace','-f','-s','4096','-e','trace=execve,mmap,munmap','-o',str(root/(label+'.trace')),*map(str,argv)],
                             cwd=project,env=env,stdout=out,stderr=err)
        row={'argv':list(map(str,argv)),'exitCode':q.returncode,'elapsedNs':time.monotonic_ns()-before}
        actions[label]=row;(root/(label+'.json')).write_text(json.dumps(row,indent=2))
        assert (q.returncode==expect if expect is not None else q.returncode!=0),row
        return (root/(label+'.trace')).read_text()
    trace=act('fresh-run','run',42)
    final=list(project.rglob('runtime-closure.json'));assert len(final)==1
    final=final[0]; proof=json.loads(final.read_text());app=Path(proof['image'])
    assert final.parent.parent.name=='native-strict-program' and app.parent==final.parent and app.is_file()
    assert proof['schema']=='cx.native-runtime-obligations.v1' and proof['accepted'] is True and proof['fullStrict'] is False
    assert proof['compileReceipt']['accepted'] is False and proof['compileReceipt']['provisional'] is True
    assert proof['linkClosure']['closed'] is True and proof['linkClosure']['runtimeMember']=='host.obj'
    assert proof['imageBytes']==app.stat().st_size and str(app) in trace
    assert len(re.findall(r'execve\("'+re.escape(str(cxc))+r'"[^\n]*"--ownership-facts=',trace))==1
    assert len(re.findall(r'execve\("'+re.escape(str(cxc))+r'"[^\n]*"--linker=cxclinker"',trace))==1
    assert any('execve("'+str(app)+'"' in row for row in trace.splitlines())
    before={p.name for p in final.parent.parent.iterdir()}
    prior={p:p.read_bytes() for p in final.parent.iterdir() if p.is_file()}
    for name,text in (
       ('wrong-capability',original.replace('native-selected-runtime-obligations-v1','unknown-runtime-obligations')),
       ('invalid-capability-type',original.replace('runtime-obligations = "native-selected-runtime-obligations-v1"','runtime-obligations = true')),
       ('internal-camelcase',original.replace('runtime-obligations =','runtimeObligations =')),
       ('no-capability',original.replace('runtime-obligations = "native-selected-runtime-obligations-v1"\n','')),
       ('two-sources',original.replace('["main.cpp"]','["main.cpp", "extra.cpp"]'))):
        manifest.write_text(text)
        trace=act(name,'run',None)
        if name in ('wrong-capability','invalid-capability-type','internal-camelcase'):
            # Must reject at actual manifest projection, not silently
            # accept an internal schema alias or change the compile mode.
            raw=(root/(name+'.stdout')).read_text()+(root/(name+'.stderr')).read_text()
            assert ('expected one of' in raw if name!='internal-camelcase' else 'unknown field' in raw),raw
        assert 'execve("'+str(app)+'"' not in trace
        assert {p.name for p in final.parent.parent.iterdir()}==before
        assert all(p.read_bytes()==b for p,b in prior.items())
    manifest.write_text(original)
    source.write_bytes((a.fixture/'role_negative_missing_free.cpp').read_bytes())
    trace=act('unsafe-source','run',None)
    assert 'execve("'+str(app)+'"' not in trace
    assert {p.name for p in final.parent.parent.iterdir()}==before
    assert all(p.read_bytes()==b for p,b in prior.items())
    source.write_bytes(good)
    (root/'observation.json').write_text(json.dumps({'scope':proof['scope'],'actualTarget':42,'freshCompile':1,'freshLink':1,
      'priorProductsConserved':True,'fullNativeStrictSelfBootstrapAccepted':False,'proof':proof,'actions':actions},indent=2))
    print('Actual CX selected runtime obligation transaction and manifest/source refusal PASS')
if __name__=='__main__':main()
