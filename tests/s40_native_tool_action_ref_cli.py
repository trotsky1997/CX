#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual synchronous borrowed tool callback; separate no-throw/throw owner trace."""
import argparse,json,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument('--root',type=Path,required=True);p.add_argument('--directory',type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    project=Path(__file__).resolve().parents[1];source=project/'tests/s40_native_tool_action_ref.cpp'
    base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          '--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0',
          '-nostdinc','-nostdinc++']
    observations={}
    def save():(out/'observations.json').write_text(json.dumps(observations,indent=2)+'\n')
    def step(label,argv,expected,trace=None):
        argv=list(map(str,argv));start=time.monotonic_ns()
        r=subprocess.run(argv if trace is None else ['strace','-qq','-e','trace=mmap,munmap','-o',str(trace),*argv],
                         cwd=out,capture_output=True,timeout=120)
        observations[label]={'argv':argv,'rc':r.returncode,'elapsedNs':time.monotonic_ns()-start}
        (out/(label+'.stdout')).write_bytes(r.stdout);(out/(label+'.stderr')).write_bytes(r.stderr);save()
        assert r.returncode==expected,(label,r.returncode,r.stderr.decode(errors='replace'))
        return r.stdout
    obj=out/'action.obj';dep=out/'action.dependencies.json';typed=out/'action.typed.json'
    step('compile',[*base,'--dependency-facts='+str(dep),'--typed-facts='+str(typed),'-c',source,'-o',obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text())
    assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size and obj.read_bytes()[:4]==b'\x7fELF'
    assert t['accepted'] and t['safety']=='ordinary-native'
    assert project/'src/tool_action_ref.hpp' in {Path(x['path']).resolve() for x in d['inputs']}
    observations['compile'].update(objectBytes=obj.stat().st_size,inputs=len(d['inputs']));save()
    exe=out/'action';link=out/'action.link.json'
    step('link',[*base,obj,'--linker=cxclinker','--link-facts',link,'-o',exe],0)
    proof=json.loads(link.read_text())['proof']
    assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==exe.stat().st_size
    observations['link']['proof']=proof;save()
    for label,args,calls in (('no-throw',['no-throw'],3),('throw',[],4)):
        trace=out/(label+'.trace')
        assert step(label,[exe,*args],42,trace)==b''
        live={};maps=unmaps=0
        for line in trace.read_text().splitlines():
            m=re.search(r'\bmmap\(NULL, (\d+), PROT_READ\|PROT_WRITE, MAP_PRIVATE\|MAP_ANONYMOUS, -1, 0\)\s+= (0x[0-9a-f]+)',line)
            if m:
                extent,address=int(m[1]),m[2];assert address not in live
                live[address]=extent;maps+=1
            u=re.search(r'\bmunmap\((0x[0-9a-f]+), (\d+)\)\s+= 0$',line)
            if u:
                address,extent=u[1],int(u[2]);assert live.pop(address,None)==extent;unmaps+=1
        observations[label].update(maps=maps,unmaps=unmaps,remaining=live,verifiedCalls=calls,
            roleBytes=16,verifiedTypedThrow=(label=='throw'));save()
        if label=='no-throw':assert maps==unmaps==0 and not live
        else:assert list(live.values()) in ([],[1048576]),(maps,unmaps,live)
    for label in ('null','temporary','copy','mutable'):
        obj=out/(label+'.obj');diag=out/(label+'.diagnostic.json')
        step(label,[*base,'--diagnostic-facts='+str(diag),'-c',project/('tests/s40_native_tool_action_ref_'+label+'.cpp'),'-o',obj],1)
        assert not obj.exists()
        report=json.loads(diag.read_text());assert not report['accepted'] and report['complete']
        assert any(row['stage']=='semantic' for row in report['diagnostics'])
    obj=out/'strict.obj';safety=out/'strict.safety.jsonl';diag=out/'strict.diagnostic.json'
    step('strict-refusal',[*base,'--strict','--safety-report='+str(safety),'--diagnostic-facts='+str(diag),'-c',source,'-o',obj],1)
    assert not obj.exists()
    if safety.exists():assert not json.loads(safety.read_text().splitlines()[-1])['accepted']
    if diag.exists():assert not json.loads(diag.read_text())['accepted']
    print('Actual Native borrowed synchronous tool action PASS')
if __name__=='__main__':main()
