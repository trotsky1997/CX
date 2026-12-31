#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real selected Native scalar parser + existing binary64 provider, no vendor fallback."""
import argparse
import json
import os
from pathlib import Path
import struct
import sys

sys.dont_write_bytecode = True


def need(ok, detail):
    if not ok:
        raise AssertionError(detail)


def read(p):
    return json.loads(p.read_bytes())


def physical(p):
    raw = p.read_bytes()
    need(raw[:6] == bytes((127,69,76,70,2,1)), p)
    h = struct.unpack_from('<16sHHIQQQIHHHHHH',raw)
    need(h[1:3] == (1,62) and h[11]==64 and 0<h[12]<=4096,p)
    need(h[6]+h[11]*h[12]<=len(raw),p)
    sections=[struct.unpack_from('<IIQQQQIIQQ',raw,h[6]+i*64) for i in range(h[12])]
    sym_indices=[i for i,v in enumerate(sections) if v[1]==2]
    need(len(sym_indices)==1,p)
    sym_index=sym_indices[0]; sym=sections[sym_index]
    need(sym[9]==24 and sym[5]%24==0 and sym[4]+sym[5]<=len(raw),p)
    names=sections[sym[6]]
    need(names[4]+names[5]<=len(raw),p)
    rows=[]
    for j in range(sym[5]//24):
        name,info,other,section,offset,size=struct.unpack_from('<IBBHQQ',raw,sym[4]+24*j)
        need(name<names[5],(p,j))
        start=names[4]+name
        end=raw.index(0,start,names[4]+names[5])
        rows.append({'id':j,'name':raw[start:end].decode('ascii'),'binding':info>>4,'type':info&15,
                     'section':section,'offset':offset,'bytes':size})
    relocs=[]
    for sec in sections:
        if sec[1]!=4: continue
        need(sec[6]==sym_index and sec[9]==24 and sec[5]%24==0 and sec[4]+sec[5]<=len(raw),p)
        for j in range(sec[5]//24):
            off,info,add=struct.unpack_from('<QQq',raw,sec[4]+24*j)
            need(info>>32<len(rows),(p,info))
            relocs.append({'name':rows[info>>32]['name'],'section':sec[7],'offset':off,'type':info&0xffffffff,'addend':add})
    return {'bytes':len(raw),'symbols':rows,'relocations':relocs}


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for flag in ('sdk','cx-source','cxc-source','receipts'):
        ap.add_argument('--'+flag,type=Path,required=True)
    a=ap.parse_args()
    sdk=a.sdk.resolve(strict=True);cx=a.cx_source.resolve(strict=True);cxc_root=a.cxc_source.resolve(strict=True)
    compiler=(sdk/'bin/cxc').resolve(strict=True)
    source=cx/'src/native_toml_scalar.cpp';header=cx/'src/native_toml_scalar.hpp'
    fixture=cx/'tests/fixtures/native_toml_scalar/main.cpp'
    harness=cxc_root/'dev/tests/native_formal_action_receipt.py'
    sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    ledger=ActionLedger(a.receipts);d=ledger.directory
    tracer=Path('/usr/bin/strace').resolve(strict=True)
    archive=sdk/'sysroot/usr/lib/cxc/freestanding-cstdlib/libcxrt-cstdlib.a'
    errno_archive=sdk/'sysroot/usr/lib/cxc/freestanding-errno/libcxrt-errno.a'
    manifest=sdk/'share/cxc/sdk.json'
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH=str(compiler.parent))
    base=[compiler,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          '--sysroot='+str(sdk/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding',
          '-fno-exceptions','-nostdinc','-nostdinc++','-O0','-I',header.parent]
    def run(label,argv,inputs,outputs,absent=(),rc=0):
        trace=d/(label+'.trace')
        syscalls='execve,execveat,connect'
        if label=='target':syscalls+=',mmap,munmap,brk'
        wrapped=[tracer,'--kill-on-exit','-f','-qq','-s','8192','-e','trace='+syscalls,'-o',trace,*argv]
        row=ledger.run(label,wrapped,inputs=[tracer,compiler,manifest,archive,errno_archive,harness,*inputs],
                       outputs=[trace,*outputs],absent=absent,expected_rc=rc,timeout=180)
        raw=trace.read_text()
        need(raw.count('execve(')==1 and 'execveat(' not in raw and 'connect(' not in raw and str(argv[0]) in raw,raw)
        return row
    observations={}
    objects=[]
    for label,src in [('scalar',source),('consumer',fixture)]:
        obj=d/(label+'.obj');deps=d/(label+'.dependencies.json');diag=d/(label+'.diagnostics.json')
        row=run(label,[*base,'--dependency-facts='+str(deps),'--diagnostic-facts='+str(diag),'-c',src,'-o',obj],
                [sdk/'sysroot',src,header],[obj,deps,diag])
        try:
            facts=read(deps);df=read(diag)
            need(facts['accepted'] and facts['complete'] and facts['objectBytes']==obj.stat().st_size and
                 df['accepted'] and df['complete'] and df['diagnosticCount']==0,(facts,df))
            paths=set()
            for item in facts['inputs']:
                q=Path(item['path']).resolve(strict=True);st=q.stat()
                need((st.st_dev,st.st_ino,st.st_size)==(item['device'],item['inode'],item['bytes']),item)
                paths.add(q)
            need({src.resolve(),header.resolve()}<=paths,paths)
            info=physical(obj);(d/(label+'.physical.json')).write_text(json.dumps(info,indent=2))
            strong={r['name'] for r in info['symbols'] if r['binding']==1 and r['type']==2 and 0<r['section']<0xff00}
            imports={r['name'] for r in info['symbols'] if r['binding']==1 and r['section']==0}
            relocation_names={r['name'] for r in info['relocations']}
            if label=='scalar':
                need(any('parse_scalar' in name for name in strong) and
                     {'strtod','cx_errno_location'}<=imports and
                     {'strtod','cx_errno_location'}<=relocation_names and
                     not imports.intersection({'malloc','calloc','realloc','free','_Znwm','_Znam'}),info)
            else:
                need('main' in strong and any('parse_scalar' in name for name in imports&relocation_names),info)
            ledger.observe(label,'observed','actual source/dependency/ELF and real scalar/conversion symbol relation')
        except Exception as e:
            ledger.observe(label,'observer-failed',str(e));raise
        objects.append(obj)
        observations[label]={'elapsedNs':row['elapsedNs'],'objectBytes':obj.stat().st_size,
                             'dependencyFiles':len(paths),'strong':sorted(strong),'imports':sorted(imports)}
    app=d/'scalar.app';link=d/'link.json'
    row=run('link',[*base,'--linker=cxclinker','--link-facts',link,*objects,'-o',app],objects,[app,link])
    proof=read(link)['proof']
    need(proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and
         proof['executableBytes']==app.stat().st_size and
         proof['sdkCstdlibArchive']==str(archive) and proof['sdkCstdlibMembersSelected']>=1 and
         proof['sdkErrnoArchive']==str(errno_archive) and proof['sdkErrnoMembersSelected']==1,proof)
    ledger.observe('link','observed','same provider and consumer, selected existing cstdlib/errno runtime; internal linker')
    observations['link']={'elapsedNs':row['elapsedNs'],'imageBytes':app.stat().st_size,'proof':proof}
    row=run('target',[app],[app],[],rc=42)
    need(not (d/'target.stdout').read_bytes() and not (d/'target.stderr').read_bytes(),d)
    raw=(d/'target.trace').read_text()
    ledger.observe('target','observed','113 deterministic typed scalar value, boundary, invalid and unsupported controls')
    observations['target']={'elapsedNs':row['elapsedNs'],'checks':113,'rc':42,
                            'mmaps':raw.count('mmap('),'munmaps':raw.count('munmap('),'brks':raw.count('brk(')}
    safety=d/'strict.jsonl';strict=d/'strict.obj'
    row=run('strict',[*base,'--strict','--safety-report='+str(safety),'-c',source,'-o',strict],
            [sdk/'sysroot',source,header],[safety],[strict],1)
    events=[json.loads(s) for s in safety.read_text().splitlines() if s]
    need(events[-1]['kind']=='summary' and events[-1]['accepted'] is False and
         events[-1]['objectBytes']==0 and any(e['kind']=='diagnostic' and e['code']=='CXN0001' for e in events),events)
    ledger.observe('strict','expected-refusal','actual expanded parser/floating/string_view scope not admitted by Native Strict')
    observations['strict']={'elapsedNs':row['elapsedNs'],'actualDiagnostics':[e for e in events if e['kind']=='diagnostic']}
    observations.update(actualActions=5,compileActions=3,linkActions=1,targetActions=1,fullStrict=False)
    (d/'observations.json').write_text(json.dumps(observations,indent=2)+'\n')
    print('ACTUAL_NATIVE_TOML_SCALAR_PASS')
if __name__=='__main__': main()
