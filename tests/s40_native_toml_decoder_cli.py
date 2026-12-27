#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native typed TOML decoder transport controls; no official corpus replay."""
import argparse,json,os,subprocess,sys,time
from pathlib import Path
sys.dont_write_bytecode=True

def need(ok,detail):
    if not ok:raise AssertionError(detail)
def read(p):return json.loads(p.read_bytes())
def identity(p):
    st=p.stat();return {'path':str(p),'device':st.st_dev,'inode':st.st_ino,'bytes':st.st_size,'mtimeNs':st.st_mtime_ns}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('sdk','sdk-discovery','cx-source','cxc-source','previous-document','receipts'):
        p.add_argument('--'+k,type=Path,required=True)
    a=p.parse_args()
    sdk=a.sdk.resolve(strict=True);cx=a.cx_source.resolve(strict=True);cxc=a.cxc_source.resolve(strict=True)
    driver=(sdk/'bin/cxc').resolve(strict=True);prior_dir=a.previous_document.resolve(strict=True)
    prev=read(prior_dir/'observation.json');meta=read(a.sdk_discovery)
    need(prev['scope']=='native-toml-document-parser' and prev['actualActions']==4 and
         prev['target']['rc']==42 and prev['link']['validatedImage'] and prev['link']['validatedInputs'],prev)
    need(meta['accepted'] and meta['profile']=='native-freestanding-runtime' and meta['driver']==str(driver) and
         meta['root']==str(sdk) and meta['work']['headerFiles']==10,meta)
    source=cx/'tests/native_toml_decoder.cpp';header=cx/'src/native_toml_parser.hpp'
    helper=cxc/'dev/tests/native_formal_action_receipt.py';weak_helper=cxc/'dev/tests/native_s40_current_posttoken_weak_inventory.py'
    physical_helper=cx/'tests/cx_s40_native_toml_scalar_cli.py'
    sys.path.insert(0,str(helper.parent));sys.path.insert(0,str(physical_helper.parent))
    from native_formal_action_receipt import ActionLedger
    from native_s40_current_posttoken_weak_inventory import elf,relation
    from cx_s40_native_toml_scalar_cli import physical
    ledger=ActionLedger(a.receipts);d=ledger.directory
    roles={'cursor':4128,'lexer':32064,'scalar':18568,'tree':85208,'reader':37672,'value':33224,'document':61328}
    retained={}
    for role,size in roles.items():
        row=prev['owners'][role];ob=row['object'];obj=Path(ob['path']).resolve(strict=True)
        need(obj.stat().st_size==size and identity(obj)==ob,(role,ob))
        dep=obj.with_name(obj.stem+'.dependencies.json')
        facts=read(dep);need(facts['accepted'] and facts['complete'] and facts['objectBytes']==size,facts)
        for item in facts['inputs']:
            q=Path(item['path']).resolve(strict=True);st=q.stat()
            need((st.st_dev,st.st_ino,st.st_size)==(item['device'],item['inode'],item['bytes']) and
                 (q.is_relative_to(cx) or q.is_relative_to(sdk/'sysroot')),item)
        retained[role]={'object':ob,'dependencyFacts':str(dep),'dependencyFiles':len(facts['inputs'])}
    (d/'retained.json').write_text(json.dumps(retained,indent=2)+'\n')
    need(prev['weakCrossProfileComparisons']==54 and prev['retainedWeakComparisons']==38 and prev['newWeakComparisons']==16,prev)
    tracer=Path('/usr/bin/strace').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH=str(driver.parent))
    flags=[driver,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23','--sysroot='+str(sdk/'sysroot'),
           '-O0','-ffreestanding','-nostdinc','-nostdinc++','--sdk-component=freestanding-runtime','-I',cx/'src']
    def run(label,argv,inputs,outputs):
        trace=d/(label+'.trace')
        row=ledger.run(label,[tracer,'--kill-on-exit','-f','-qq','-s','8192','-e',
                       'trace=execve,execveat,connect','-o',trace,*argv],inputs=[tracer,driver,helper,weak_helper,
                       physical_helper,a.sdk_discovery.resolve(),*inputs],outputs=[trace,*outputs],timeout=180)
        raw=trace.read_text()
        need(raw.count('execve(')==1 and 'execveat(' not in raw and 'connect(' not in raw and str(argv[0]) in raw,raw)
        return row
    decoder=d/'decoder.obj';deps=d/'decoder.dependencies.json';diag=d/'decoder.diagnostic.json'
    compile_row=run('decoder',[*flags,'--dependency-facts='+str(deps),'--diagnostic-facts='+str(diag),'-c',source,'-o',decoder],
                    [sdk/'sysroot',source,header],[decoder,deps,diag])
    facts=read(deps);g=read(diag)
    need(facts['accepted'] and facts['complete'] and facts['objectBytes']==decoder.stat().st_size and
         g['accepted'] and g['complete'] and g['diagnosticCount']==0,(facts,g))
    paths=set()
    for item in facts['inputs']:
        q=Path(item['path']).resolve(strict=True);st=q.stat()
        need((st.st_dev,st.st_ino,st.st_size)==(item['device'],item['inode'],item['bytes']),item);paths.add(q)
    need({source,header}<=paths,paths)
    info=physical(decoder);(d/'decoder.physical.json').write_text(json.dumps(info,indent=2)+'\n')
    document=physical(Path(retained['document']['object']['path']))
    strong={r['name'] for r in document['symbols'] if r['binding']==1 and r['type']==2 and 0<r['section']<0xff00}
    imports={r['name'] for r in info['symbols'] if r['binding']==1 and r['section']==0}
    relocs={r['name'] for r in info['relocations']}
    edges=sorted(x for x in imports&relocs&strong if '14parse_document' in x)
    need(len(edges)==1 and {'fread','fwrite','fflush','cx_stdio_stdin','cx_stdio_stdout','cx_stdio_stderr'}<=imports,info)
    scalar_weak=elf(Path(retained['scalar']['object']['path']));fresh=elf(decoder)
    exact=[]
    for name in sorted(scalar_weak.keys()&fresh.keys()):
        difference,aliases=relation(scalar_weak[name],fresh[name])
        exact.append({'symbol':name,'different':difference,'literalCandidates':aliases})
    (d/'decoder-cross-profile.json').write_text(json.dumps(exact,indent=2)+'\n')
    need(not any(x['different'] or x['literalCandidates'] for x in exact),exact)
    ledger.observe('decoder','observed','actual read/write and parse_document ABI relocation; cross-profile exact compatibility')
    for item in retained.values():need(identity(Path(item['object']['path']))==item['object'],item)
    objects=[Path(retained[k]['object']['path']) for k in roles]+[decoder]
    app=d/'native-toml-decoder';link=d/'link.json'
    link_row=run('link',[*flags,'--linker=cxclinker','--link-facts',link,*objects,'-o',app],objects,[app,link])
    proof=read(link)['proof'];need(proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and
        proof['executableBytes']==app.stat().st_size,proof)
    ledger.observe('link','observed','same actual seven prior owners plus one new test-only decoder')
    valid=(b'min=-9223372036854775808\nhex=0x7fff_ffff_ffff_ffff\nf=0.1\nzero=-0.0\nsub=4.9406564584124654e-324\n'
           b'inf=+inf\nnan=nan\nlocal=1979-05-27t07:32:00.1\nutc=1979-05-27 07:32:00z\n'
           b'date=2000-02-29\ntime=00:00:00.123\nflag=true\nstring="q\\u0000\\u03b1\\"\\\\\\n"\n'
           b'arr=[1,false,{type="string",value="table"}]\n[[items]]\nname="x"\n[[items]]\nname="y"\n')
    cases=[('typed',valid,0),('invalid',b'a=1\na=2\n',2),('unsupported',b'v=1e309\n',3),
           ('resource',b'v='+b'['*258+b'1'+b']'*258+b'\n',4)]
    events=[]
    def tag(t,v):return {'type':t,'value':v}
    expected={'min':tag('integer','-9223372036854775808'),'hex':tag('integer','9223372036854775807'),
        'f':tag('float-bits','3fb999999999999a'),'zero':tag('float-bits','8000000000000000'),
        'sub':tag('float-bits','0000000000000001'),'inf':tag('float-bits','7ff0000000000000'),
        'local':tag('datetime-local','1979-05-27t07:32:00.1'),'utc':tag('datetime','1979-05-27 07:32:00z'),
        'date':tag('date-local','2000-02-29'),'time':tag('time-local','00:00:00.123'),'flag':tag('bool','true'),
        'string':tag('string','q\x00\u03b1"\\\n'),'arr':[tag('integer','1'),tag('bool','false'),
        {'type':tag('string','string'),'value':tag('string','table')}],
        'items':[{'name':tag('string','x')},{'name':tag('string','y')}]}
    for label,data,expected_rc in cases:
        input_file=d/(label+'.toml');input_file.write_bytes(data);trace=d/(label+'.trace')
        argv=[str(tracer),'--kill-on-exit','-f','-qq','-s','8192','-e','trace=execve,execveat,connect','-o',str(trace),str(app)]
        start=time.monotonic_ns()
        with input_file.open('rb') as inp,(d/(label+'.stdout')).open('xb') as out,(d/(label+'.stderr')).open('xb') as err:
            try:
                process=subprocess.run(argv,stdin=inp,stdout=out,stderr=err,cwd=d,timeout=30)
                rc=process.returncode
            except subprocess.TimeoutExpired:rc=None
        event={'label':label,'argv':argv,'input':identity(input_file),'decoder':identity(app),'exitCode':rc,
               'elapsedNs':time.monotonic_ns()-start,'status':'executed'}
        events.append(event);(d/'target-actions.json').write_text(json.dumps(events,indent=2)+'\n')
        raw=trace.read_text()
        need(rc==expected_rc and raw.count('execve(')==1 and 'execveat(' not in raw and 'connect(' not in raw,(label,rc,raw))
        stdout=(d/(label+'.stdout')).read_bytes();stderr=(d/(label+'.stderr')).read_bytes()
        if rc==0:
            got=json.loads(stdout);nan=got.pop('nan')
            bits=int(nan['value'],16)
            need(got==expected and nan['type']=='float-bits' and len(nan['value'])==16 and
                 bits&0x7ff0000000000000==0x7ff0000000000000 and bits&0x000fffffffffffff and not stderr,got)
        else:
            diagrow=json.loads(stderr)
            need(not stdout and diagrow['schema']=='cx.native-toml-decode-error.v1' and
                diagrow['status']=={2:'invalid',3:'unsupported',4:'resource'}[rc] and
                diagrow['code']=={2:7,3:10,4:11}[rc],diagrow)
            if rc==2:need(diagrow['byte']==4 and diagrow['line']==2 and diagrow['hasRelated'] and diagrow['relatedByte']==0,diagrow)
            if rc==3:need(diagrow['scalar']==2,diagrow)
        event['status']='observed';event['stdoutBytes']=len(stdout);event['stderrBytes']=len(stderr)
        (d/'target-actions.json').write_text(json.dumps(events,indent=2)+'\n')
    result={'scope':'native-toml-test-decoder-transport','decoder':identity(app),'selectedSdk':str(sdk),
            'compileActions':1,'linkActions':1,'targetActions':4,'actualActions':6,'priorObjects':retained,
            'compileNs':compile_row['elapsedNs'],'objectBytes':decoder.stat().st_size,'dependencyFiles':len(paths),
            'linkNs':link_row['elapsedNs'],'link':proof,'parseDocumentEdge':edges,'newCrossProfileComparisons':len(exact),
            'targets':events,'officialCorpusRun':False,'fullConformance':False}
    (d/'observation.json').write_text(json.dumps(result,indent=2)+'\n')
    print('ACTUAL_NATIVE_TOML_DECODER_TRANSPORT_PASS')
if __name__=='__main__':main()
