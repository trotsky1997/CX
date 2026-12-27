#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual private scalar TLS Strict source and physical ELF proof."""
import argparse
import ast
import json
import os
import re
import struct
import subprocess
import tempfile
import time
from collections import Counter
from pathlib import Path

Q=r'"(?:[^"\\]|\\.)*"'
EXEC=re.compile(r'(?m)^(\d+\.\d+)\s+execve\(('+Q+r'), \[(.*?)\],.*\)\s+=\s+0$')
EXIT=re.compile(r'(?m)^(\d+\.\d+)\s+\+\+\+ exited with (\d+) \+\+\+$')


def header(data,kind):
    assert data[:6]==b'\x7fELF\x02\x01'
    row=struct.unpack_from('<16sHHIQQQIHHHHHH',data)
    assert row[1]==kind and row[2]==62
    return row


def object_tls(path):
    data=path.read_bytes()
    e=header(data,1)
    base,ent,count=e[6],e[11],e[12]
    assert ent==64 and base+ent*count<=len(data)
    sections=[struct.unpack_from('<IIQQQQIIQQ',data,base+i*64) for i in range(count)]
    tls_sections=[{'index':i,'type':row[1],'bytes':row[5]} for i,row in enumerate(sections) if row[2]&0x400]
    symbols={}
    for i,row in enumerate(sections):
        if row[1]!=2:continue
        offset,size,link,entry=row[4],row[5],row[6],row[9]
        assert entry==24 and size%entry==0 and offset+size<=len(data)
        strings=sections[link]
        table=data[strings[4]:strings[4]+strings[5]]
        names={}
        for j,p in enumerate(range(offset,offset+size,entry)):
            name,info,other,section,value,extent=struct.unpack_from('<IBBHQQ',data,p)
            if info&15==6:
                end=table.index(b'\0',name)
                assert info>>4==0 and extent==4 and section<count and sections[section][2]&0x400
                names[j]={'name':table[name:end].decode('ascii'),'bytes':extent,'section':section}
        symbols[i]=names
    relocs=[]
    for row in sections:
        if row[1]!=4:continue # ELF64 RELA
        offset,size,link,entry=row[4],row[5],row[6],row[9]
        assert entry==24 and size%entry==0 and offset+size<=len(data)
        for p in range(offset,offset+size,entry):
            place,info,addend=struct.unpack_from('<QQq',data,p)
            if info&0xffffffff==23: # R_X86_64_TPOFF32
                sym=symbols[link][info>>32]
                relocs.append({'symbol':sym['name'],'offset':place,'addend':addend})
    flat=[sym for table in symbols.values() for sym in table.values()]
    assert len(flat)==4 and sum(x['bytes'] for x in flat)==16
    assert sum(x['bytes'] for x in tls_sections)==16
    assert len(relocs)>0 and len({r['symbol'] for r in relocs})==4
    return {'sections':tls_sections,'symbols':flat,'tpoff32Relocations':len(relocs),
            'relocationsBySymbol':dict(Counter(r['symbol'] for r in relocs))}


def image_tls(path):
    data=path.read_bytes()
    e=header(data,2)
    base,ent,count=e[5],e[9],e[10]
    assert ent==56 and base+ent*count<=len(data)
    segments=[]
    for p in range(base,base+ent*count,ent):
        kind,flags,offset,vaddr,paddr,file_bytes,memory_bytes,align=struct.unpack_from('<IIQQQQQQ',data,p)
        if kind==7: # PT_TLS
            segments.append({'fileBytes':file_bytes,'memoryBytes':memory_bytes,'alignment':align,'offset':offset})
    assert len(segments)==1
    tls=segments[0]
    assert tls['memoryBytes']>=16 and tls['fileBytes']<=tls['memoryBytes']
    assert tls['offset']+tls['fileBytes']<=len(data)
    return tls


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--work',type=Path)
    p.add_argument('--receipts',type=Path,required=True)
    p.add_argument('--strace',default='strace')
    args=p.parse_args()
    cxc=args.cxc.resolve(strict=True)
    sdk=cxc.parent.parent
    fixture=Path(__file__).resolve().parent/'fixtures/s40-private-tls-trace'
    receipts=args.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='s40-private-tls-',dir=args.work) as tmp:
        root=Path(tmp).resolve()
        env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
        env.update(HOME=str(root),NO_COLOR='1',LC_ALL='C')
        flags=['--backend=native','--compile-device=cpu','-std=c++23','-nostdinc','-nostdinc++',
               f'--sysroot={sdk/"sysroot"}','-O0']
        app=root/'private-tls'
        obj=root/'private-tls.o'
        proof=root/'private-tls.safety.jsonl'

        def invoke(label,argv,expected):
            prefix=receipts/f'{label}.trace'
            cmd=[args.strace,'-ff','-ttt','-s','8192','-e',
                 'trace=execve,exit,exit_group,connect,openat,read,newfstatat,statx,readlink,getdents64,mmap,munmap,brk,arch_prctl',
                 '-o',str(prefix),*map(str,argv)]
            start=time.monotonic_ns()
            result=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-start
            (receipts/f'{label}.stdout').write_bytes(result.stdout)
            (receipts/f'{label}.stderr').write_bytes(result.stderr)
            events=[]; calls=Counter(); total=0; fs_sets=0
            for trace in sorted(receipts.glob(prefix.name+'.*')):
                text=trace.read_text(errors='replace')
                total+=trace.stat().st_size
                calls.update({name:len(re.findall(r'(?m)^\d+\.\d+\s+'+name+r'\(',text))
                    for name in ('connect','openat','read','newfstatat','statx','readlink','getdents64','mmap','munmap','brk','arch_prctl')})
                fs_sets+=len(re.findall(r'(?m)^\d+\.\d+\s+arch_prctl\(ARCH_SET_FS,.*\)\s+=\s+0$',text))
                assert not re.search(r'(?m)^\d+\.\d+\s+connect\([^,\n]*,\s*\{sa_family=AF_INET6?\b',text)
                for line in text.splitlines():
                    if re.match(r'^\d+\.\d+\s+(?:openat|newfstatat|statx|readlink)\(',line):
                        assert not re.search(r'"/usr/include/(?:c\+\+|bits/)',line)
                launches=list(EXEC.finditer(text))
                if not launches:continue
                assert len(launches)==1,(label,trace)
                m=launches[0];last=EXIT.search(text)
                assert last,(label,trace)
                exe=Path(ast.literal_eval(m[2])).resolve()
                av=[ast.literal_eval(x) for x in re.findall(Q,m[3])]
                if exe==cxc:
                    kind='link' if '--linker=cxclinker' in av else 'compile' if '-c' in av else 'other'
                    assert kind!='other' and '--backend=native' in av and '--compile-device=cpu' in av
                    if kind=='compile':assert '--strict' in av
                else:
                    assert exe==app,(label,exe)
                    kind='target'
                events.append({'exe':str(exe),'argv':av,'start':m[1],'end':last[1],'exit':int(last[2]),'kind':kind})
            assert len(events)==1 and events[0]['exit']==result.returncode,(label,events)
            (receipts/f'{label}.events.json').write_text(json.dumps(events,indent=2))
            print(label+'_actual_process_counts='+json.dumps(dict(Counter(e['kind'] for e in events)),sort_keys=True)
                  +f' calls={json.dumps(dict(calls),sort_keys=True)} trace_bytes={total} acceptedFsSets={fs_sets}',flush=True)
            print(f'{label}: rc={result.returncode} elapsed_ns={elapsed}',flush=True)
            if expected=='reject':assert result.returncode!=0 and events[0]['kind']=='compile'
            else:assert result.returncode==expected,(label,result.stdout,result.stderr)
            return result,events[0],fs_sets

        _,event,_=invoke('tls-compile',[cxc,*flags,'--strict',f'--safety-report={proof}',
            '-c',fixture/'private_work.cpp','-o',obj],0)
        rows=[json.loads(l) for l in proof.read_text().splitlines() if l.strip()]
        policy,summary=rows[0],rows[-1]
        assert policy['coreTlsScope']=='native-private-scalar-tls-v1'
        assert policy['frontend']=='CXCfronted' and policy['backend']=='native' and policy['fullStrict'] is False
        assert summary['accepted'] is True and summary['errors']==0 and summary['unsafe']==0
        assert all(summary[k] is True for k in ('validatedABI','validatedLowIR','validatedMachine','validatedObject'))
        assert summary['tlsPhysicalRegions']==4 and summary['tlsDeclarationChecks']==4
        assert summary['tlsReadChecks']==68 and summary['tlsWriteChecks']==64
        assert summary['tlsAddressChecks']>0 and summary['tlsRelocationChecks']>0
        assert summary['objectBytes']==obj.stat().st_size
        print('tls_actual_safety='+json.dumps({'policy':policy,'summary':summary},sort_keys=True),flush=True)
        physical=object_tls(obj)
        print('tls_actual_elf_object='+json.dumps(physical,sort_keys=True),flush=True)
        previous=obj.read_bytes()

        linkfacts=root/'private-tls.link.json'
        _,event,_=invoke('tls-internal-link',[cxc,*flags,obj,'--linker=cxclinker','--link-facts',linkfacts,'-o',app],0)
        assert event['kind']=='link'
        link=json.loads(linkfacts.read_text())['proof']
        assert link['accepted'] is True and link['validatedInputs'] is True and link['validatedImage'] is True
        assert link['linker']=='cxclinker' and link['executableBytes']==app.stat().st_size
        assert link['runtimeTlsStartup'] is True
        image=image_tls(app)
        assert image['fileBytes']==link['runtimeTlsFileBytes'] and image['memoryBytes']==link['runtimeTlsMemoryBytes']
        assert link['runtimeTlsRelocations']>=physical['tpoff32Relocations']
        print('tls_actual_physical='+json.dumps({'objectBytes':obj.stat().st_size,'executableBytes':app.stat().st_size,
            'linkObjects':link['objects'],'relocations':link['relocations'],'tlsImage':image,
            'tlsBlockBytes':link['runtimeTlsBlockBytes'],'tlsRelocations':link['runtimeTlsRelocations'],
            'tlsStartup':link['runtimeTlsStartup']},sort_keys=True),flush=True)
        _,event,fs_sets=invoke('tls-target',[app],42)
        assert event['kind']=='target' and fs_sets==1

        neg=root/'external-tls.safety.jsonl'
        result,event,_=invoke('tls-external-refusal',[cxc,*flags,'--strict',f'--safety-report={neg}',
            '-c',fixture/'external_tls.cpp','-o',obj],'reject')
        assert event['kind']=='compile' and obj.read_bytes()==previous
        errors=[json.loads(l) for l in neg.read_text().splitlines() if l.strip()]
        assert errors[-1]['accepted'] is False and errors[-1]['errors']>0
        actual=[r for r in errors if r['kind']=='diagnostic']
        assert any(Path(r['file']).name=='external_tls.cpp' and r['line']==2 and r['code']=='CXN0001' and r['unsupported'] is True for r in actual),actual
        print('tls_external_actual_rejection='+json.dumps(actual,sort_keys=True),flush=True)
        print('S40_PRIVATE_TLS_TRACE_PASS invocations=4 fullBootstrapClaimed=false',flush=True)


if __name__=='__main__':
    main()
