#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native/Hosted counted console witness, exact counted bytes and failures."""
import argparse,collections,json,re,subprocess,time
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--root',type=Path);p.add_argument('--directory',type=Path,required=True);p.add_argument('--hosted',action='store_true')
a=p.parse_args();d=a.directory.resolve();d.mkdir(parents=True,exist_ok=False)
project=Path(__file__).resolve().parent.parent;source=project/'tests/s40_console_bytes.cpp'
seen={}
def save():(d/'observations.json').write_text(json.dumps(seen,indent=2)+'\n')
def run(name,argv,rc=0):
    argv=list(map(str,argv));begin=time.monotonic_ns();r=subprocess.run(argv,cwd=d,capture_output=True,timeout=90)
    seen[name]={'argv':argv,'rc':r.returncode,'elapsedNs':time.monotonic_ns()-begin}
    (d/(name+'.stdout')).write_bytes(r.stdout);(d/(name+'.stderr')).write_bytes(r.stderr);save()
    if r.returncode!=rc:raise RuntimeError((name,r.returncode,r.stderr.decode(errors='replace')))
    return r.stdout,r.stderr
exe=d/'console'
if a.hosted:
    run('compile-link',['g++','-std=c++23','-O0',source,'-o',exe])
else:
    root=a.root.resolve(strict=True);base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23','--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0','-nostdinc','-nostdinc++']
    obj=d/'console.obj';deps=d/'console.dependencies.json';facts=d/'console.link.json'
    run('compile',[*base,'--dependency-facts='+str(deps),'-c',source,'-o',obj])
    selected=root/'sysroot/usr/lib/cxc/freestanding-output'
    deps=json.loads(deps.read_text());assert deps['accepted'] and deps['complete'] and deps['objectBytes']==obj.stat().st_size
    paths={Path(row['path']).resolve(strict=True) for row in deps['inputs']}
    assert {project/'src/console_bytes.hpp',selected/'include/cx/native_output_api.hpp',selected/'include/cx/native_output.hpp'}<=paths
    seen['compile']['objectBytes']=obj.stat().st_size;seen['compile']['inputPaths']=sorted(map(str,paths));save()
    run('link',[*base,'--linker=cxclinker','--link-facts',facts,obj,'-o',exe])
    proof=json.loads(facts.read_text())['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
    assert proof['sdkOutputArchive']==str(selected/'libcxrt-output.a') and proof['sdkOutputMembersDecoded']==proof['sdkOutputMembersSelected']==1
    seen['link']['proof']=proof;save()
(d/'read-only.bin').write_bytes(b'keep')
trace=d/'target.trace'
out,err=run('target',['strace','-qq','-e','trace=write,writev,openat,close,mmap,munmap','-o',trace,exe],42)
assert out==b'version:a\0b\n\xc3\xa9' and err==b'error:x\0y\n',(out,err)
assert (d/'owned.bin').read_bytes()==b'file:a\0b!' and (d/'read-only.bin').read_bytes()==b'keep' and (d/'invalid.bin').read_bytes()==b''
counts=collections.Counter()
for line in trace.read_text().splitlines():
    m=re.match(r'([a-z0-9_]+)\(',line)
    if m:counts[m.group(1)]+=1
seen['target']['stdoutBytes']=len(out);seen['target']['stderrBytes']=len(err);seen['target']['ownedBytes']=9
seen['target']['syscalls']=dict(counts);seen['target']['executableBytes']=exe.stat().st_size;save()
print('Actual counted console bytes/sticky failures PASS hosted='+str(a.hosted))
