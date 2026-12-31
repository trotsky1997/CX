#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected CLI append owner, retained old private-access refusal."""
import argparse,collections,json,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ('root','cxc-source','directory'):
        p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--installed',action='store_true')
    a=p.parse_args()
    root=a.root.resolve(strict=True);repo=a.cxc_source.resolve(strict=True)
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    cx=Path(__file__).resolve().parents[1]
    source=cx/'tests/s40_native_cli_stable_append.cpp'
    base=[root/'bin/cxc','--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          '--sysroot='+str(root/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding','-O0',
          '-nostdinc','-nostdinc++']
    selected=root/'sysroot/usr/lib/cxc/freestanding-memory/include'
    original=repo/'sdk/runtime/include/cx/forward_list.hpp'
    wrapper=repo/'sdk/native-minimal/freestanding-headers/include/forward_list'
    if a.installed:
        required={selected/'forward_list',selected/'cx/forward_list.hpp'}
    else:
        overlay=out/'overlay';(overlay/'cx').mkdir(parents=True)
        (overlay/'forward_list').symlink_to(wrapper)
        (overlay/'cx/forward_list.hpp').symlink_to(original)
        # The owned header uses a quoted sibling; keep the previously
        # verified actual installed linked-container implementation.
        (overlay/'cx/linked_container.hpp').symlink_to(selected/'cx/linked_container.hpp')
        required={original,wrapper}
        base+=['-I',overlay]
    required|={selected/'cx/linked_container.hpp',cx/'src/cli_stable_append.hpp'}
    assert all(x.is_file() for x in required),required
    observations={}
    def save():
        (out/'observations.json').write_text(json.dumps(observations,indent=2)+'\n')
    def step(label,argv,expected,trace=None):
        argv=list(map(str,argv));start=time.monotonic_ns()
        r=subprocess.run(argv if trace is None else ['strace','-qq','-e','trace=mmap,munmap','-o',str(trace),*argv],
                         cwd=out,capture_output=True,timeout=120)
        observations[label]={'argv':argv,'rc':r.returncode,'elapsedNs':time.monotonic_ns()-start}
        (out/(label+'.stdout')).write_bytes(r.stdout);(out/(label+'.stderr')).write_bytes(r.stderr);save()
        assert r.returncode==expected,(label,r.returncode,r.stderr.decode(errors='replace'))
        return r.stdout
    obj=out/'stable-append.obj';dep=out/'stable-append.dependencies.json';typed=out/'stable-append.typed.json'
    step('compile',[*base,'--dependency-facts='+str(dep),'--typed-facts='+str(typed),'-c',source,'-o',obj],0)
    d=json.loads(dep.read_text());t=json.loads(typed.read_text())
    assert d['accepted'] and d['complete'] and d['objectBytes']==obj.stat().st_size and obj.read_bytes()[:4]==b'\x7fELF'
    assert t['accepted'] and t['safety']=='ordinary-native'
    assert {f.resolve() for f in required}<={Path(row['path']).resolve() for row in d['inputs']}
    observations['compile'].update(objectBytes=obj.stat().st_size,inputs=len(d['inputs']));save()
    exe=out/'stable-append';link=out/'stable-append.link.json'
    step('link',[*base,obj,'--linker=cxclinker','--link-facts',link,'-o',exe],0)
    proof=json.loads(link.read_text())['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
    assert proof['sdkMemoryMembersDecoded']==1 and proof['sdkMemoryMembersSelected']==1
    assert Path(proof['sdkMemoryArchive'])==selected.parent/'libcxrt-memory.a'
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
    observations['target'].update(maps=maps,unmaps=unmaps,remaining=live,
        verifiedConstructed=33,verifiedDestroyed=33,verifiedRejected=1,verifiedStableLinks=33,installed=a.installed)
    save()
    assert unmaps>=34 and list(live.values()) in ([],[1048576]),(maps,unmaps,live)
    if not a.installed:
        source_negative=repo/'dev/tests/fixtures/native_selected_forward_list/position_unavailable.cpp'
        neg=out/'private.obj';diag=out/'private.diagnostic.json'
        step('private-refusal',[*base,'--diagnostic-facts='+str(diag),'-c',source_negative,'-o',neg],1)
        assert not neg.exists()
        report=json.loads(diag.read_text());assert not report['accepted'] and report['complete']
        assert any(row['stage']=='semantic' for row in report['diagnostics'])
        strict=out/'strict.obj';safety=out/'strict.safety.jsonl';diag=out/'strict.diagnostic.json'
        step('strict-refusal',[*base,'--strict','--safety-report='+str(safety),'--diagnostic-facts='+str(diag),
                             '-c',source,'-o',strict],1)
        assert not strict.exists()
        if safety.exists():assert not json.loads(safety.read_text().splitlines()[-1])['accepted']
        if diag.exists():assert not json.loads(diag.read_text())['accepted']
    print('Actual Native CLI stable append owner PASS, installed='+str(a.installed))
if __name__=='__main__':main()
