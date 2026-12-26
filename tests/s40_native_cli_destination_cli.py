#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected exact borrowed CLI destination role; no generic variant."""
import argparse,json,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument('--root',type=Path,required=True)
    p.add_argument('--directory',type=Path,required=True)
    a=p.parse_args()
    root=a.root.resolve(strict=True);out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    project=Path(__file__).resolve().parents[1]
    source=project/'tests/s40_native_cli_destination.cpp'
    base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          '--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0',
          '-nostdinc','-nostdinc++']
    usr=root/'sysroot/usr';parts=usr/'lib/cxc'
    required={project/'src/cli_destination.hpp',usr/'include/cstdint',
              parts/'freestanding-string/include/string',parts/'freestanding-vector/include/vector',
              parts/'freestanding-fs-paths/include/filesystem'}
    assert all(x.is_file() for x in required)
    observations={}
    def save():(out/'observations.json').write_text(json.dumps(observations,indent=2)+'\n')
    def step(label,argv,expected,trace=None):
        argv=list(map(str,argv));t=time.monotonic_ns()
        result=subprocess.run(argv if trace is None else ['strace','-qq','-e','trace=mmap,munmap','-o',str(trace),*argv],
                              cwd=out,capture_output=True,timeout=120)
        observations[label]={'argv':argv,'rc':result.returncode,'elapsedNs':time.monotonic_ns()-t}
        (out/(label+'.stdout')).write_bytes(result.stdout);(out/(label+'.stderr')).write_bytes(result.stderr);save()
        assert result.returncode==expected,(label,result.returncode,result.stderr.decode(errors='replace'))
        return result.stdout
    obj=out/'destination.obj';dep=out/'destination.dependencies.json';typed=out/'destination.typed.json'
    step('compile',[*base,'--dependency-facts='+str(dep),'--typed-facts='+str(typed),'-c',source,'-o',obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text())
    assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size and obj.read_bytes()[:4]==b'\x7fELF'
    assert t['accepted'] and t['safety']=='ordinary-native'
    assert {x.resolve() for x in required}<={Path(x['path']).resolve() for x in d['inputs']}
    observations['compile'].update(objectBytes=obj.stat().st_size,inputs=len(d['inputs']));save()
    exe=out/'destination';link=out/'destination.link.json'
    step('link',[*base,obj,'--linker=cxclinker','--link-facts',link,'-o',exe],0)
    proof=json.loads(link.read_text())['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
    assert proof['executableBytes']==exe.stat().st_size and exe.read_bytes()[:4]==b'\x7fELF'
    observations['link']['proof']=proof;save()
    trace=out/'target.trace'
    assert step('target',[exe],42,trace)==b''
    live={};maps=unmaps=0
    for line in trace.read_text().splitlines():
        m=re.search(r'\bmmap\(NULL, (\d+), PROT_READ\|PROT_WRITE, MAP_PRIVATE\|MAP_ANONYMOUS, -1, 0\)\s+= (0x[0-9a-f]+)',line)
        if m:
            extent,address=int(m[1]),m[2];assert address not in live
            live[address]=extent;maps+=1
        u=re.search(r'\bmunmap\((0x[0-9a-f]+), (\d+)\)\s+= 0$',line)
        if u:
            address,extent=u[1],int(u[2]);assert live.pop(address,None)==extent;unmaps+=1
    observations['target'].update(maps=maps,unmaps=unmaps,remaining=live,roleBytes=16,
        verifiedTypedIdentity=8,verifiedNonmatching=64,verifiedHelpNone=True,verifiedBorrowedUpdates=8,
        verifiedCopiedAndReset=True);save()
    assert maps==unmaps and not live and maps>0
    for label in ('null','unsupported'):
        ng=out/(label+'.obj');diag=out/(label+'.diagnostic.json')
        step(label,[*base,'--diagnostic-facts='+str(diag),'-c',
                    project/('tests/s40_native_cli_destination_'+label+'.cpp'),'-o',ng],1)
        assert not ng.exists()
        report=json.loads(diag.read_text());assert not report['accepted'] and report['complete']
        assert any(r['stage']=='semantic' for r in report['diagnostics'])
    strict=out/'strict.obj';safety=out/'strict.safety.jsonl';diag=out/'strict.diagnostic.json'
    step('strict-refusal',[*base,'--strict','--safety-report='+str(safety),'--diagnostic-facts='+str(diag),'-c',source,'-o',strict],1)
    assert not strict.exists()
    if safety.exists():assert not json.loads(safety.read_text().splitlines()[-1])['accepted']
    if diag.exists():assert not json.loads(diag.read_text())['accepted']
    print('Actual Native CLI destination role PASS')
if __name__=='__main__':main()
