#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinary Native zero-copy bounded safety receipt row cursor."""
import argparse,collections,json,re,subprocess,time
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--root',type=Path,required=True);p.add_argument('--directory',type=Path,required=True)
a=p.parse_args();root=a.root.resolve(strict=True);d=a.directory.resolve();d.mkdir(parents=True,exist_ok=False)
project=Path(__file__).resolve().parent.parent;source=project/'tests/s40_native_jsonl_lines.cpp'
base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23','--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0','-nostdinc','-nostdinc++']
seen={}
def save():(d/'observations.json').write_text(json.dumps(seen,indent=2)+'\n')
def run(name,argv,rc=0):
    argv=list(map(str,argv));start=time.monotonic_ns();r=subprocess.run(argv,cwd=d,capture_output=True,timeout=60)
    seen[name]={'argv':argv,'rc':r.returncode,'elapsedNs':time.monotonic_ns()-start}
    (d/(name+'.stdout')).write_bytes(r.stdout);(d/(name+'.stderr')).write_bytes(r.stderr);save()
    if r.returncode!=rc:raise RuntimeError((name,r.returncode,r.stderr.decode(errors='replace')))
    return r.stdout
obj=d/'jsonl.obj';depfile=d/'jsonl.dependencies.json'
run('compile',[*base,'--dependency-facts='+str(depfile),'-c',source,'-o',obj])
dep=json.loads(depfile.read_text());assert dep['accepted'] and dep['complete'] and dep['objectBytes']==obj.stat().st_size
assert project/'src/native_jsonl_lines.hpp' in {Path(row['path']).resolve(strict=True)for row in dep['inputs']}
seen['compile']['objectBytes']=obj.stat().st_size;seen['compile']['inputs']=len(dep['inputs']);save()
exe=d/'jsonl';linkfile=d/'jsonl.link.json'
run('link',[*base,'--linker=cxclinker','--link-facts',linkfile,obj,'-o',exe])
proof=json.loads(linkfile.read_text())['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
seen['link']['proof']=proof;save()
trace=d/'target.trace'
out=run('target',['strace','-qq','-e','trace=mmap,munmap,write','-o',trace,exe],42)
assert out==b'JSONL_WORK small_bytes=19 max_bytes=1048576 max_rows=4098 row_bytes=12294 overflow_examined=12295\n',out
maps=collections.Counter();unmaps=collections.Counter();writes=0
for line in trace.read_text().splitlines():
    if line.startswith('write('):writes+=1
    m=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',line)
    if m:maps[(m.group(2),int(m.group(1)))]+=1
    m=re.search(r'\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0',line)
    if m:unmaps[(m.group(1),int(m.group(2)))]+=1
seen['target'].update(maps=sum(maps.values()),unmaps=sum(unmaps.values()),matched=maps==unmaps,writes=writes);save()
assert maps==unmaps and sum(maps.values())>0
print('Actual Native counted receipt lines PASS')
