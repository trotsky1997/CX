#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,subprocess,time
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--root',type=Path,required=True);p.add_argument('--directory',type=Path,required=True)
a=p.parse_args();root=a.root.resolve(strict=True);d=a.directory.resolve();d.mkdir(parents=True,exist_ok=False)
source=Path(__file__).resolve().parent/'s40_protocol_names.cpp'
base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23','--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0','-nostdinc','-nostdinc++']
seen={}
def save():(d/'observations.json').write_text(json.dumps(seen,indent=2)+'\n')
def run(name,argv,rc=0):
    argv=list(map(str,argv));start=time.monotonic_ns();r=subprocess.run(argv,cwd=d,capture_output=True,timeout=60)
    seen[name]={'argv':argv,'rc':r.returncode,'elapsedNs':time.monotonic_ns()-start}
    (d/(name+'.stdout')).write_bytes(r.stdout);(d/(name+'.stderr')).write_bytes(r.stderr);save()
    if r.returncode!=rc:raise RuntimeError((name,r.returncode,r.stderr.decode(errors='replace')))
obj=d/'protocol.obj';facts=d/'protocol.dependencies.json'
run('compile',[*base,'--dependency-facts='+str(facts),'-c',source,'-o',obj])
dep=json.loads(facts.read_text());assert dep['accepted'] and dep['complete'] and dep['objectBytes']==obj.stat().st_size
assert source.parent.parent/'src/cli_protocol_names.hpp' in {Path(row['path']).resolve(strict=True)for row in dep['inputs']}
seen['compile']['objectBytes']=obj.stat().st_size;seen['compile']['inputs']=len(dep['inputs']);save()
exe=d/'protocol';facts=d/'protocol.link.json'
run('link',[*base,'--linker=cxclinker','--link-facts',facts,obj,'-o',exe])
proof=json.loads(facts.read_text())['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
seen['link']['proof']=proof;save()
run('target',[exe,'serve','mcp','dap','lsp','repl','debug','protocol','Serve','MCP','server','replx','protocolx','', 'build'],42)
print('Actual Native fixed manual protocol predicate PASS')
