#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual retained six Native TOML owners + original document parser and integrated fixture."""
import argparse
import json
import os
from pathlib import Path
import re
import sys

sys.dont_write_bytecode=True


def need(ok, detail):
    if not ok:raise AssertionError(detail)


def read(p):return json.loads(p.read_bytes())


def identity(p):
    st=p.stat()
    return {'path':str(p),'device':st.st_dev,'inode':st.st_ino,'bytes':st.st_size,'mtimeNs':st.st_mtime_ns}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('sdk','sdk-discovery','cx-source','cxc-source','receipts'):
        p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args()
    sdk=a.sdk.resolve(strict=True);cx=a.cx_source.resolve(strict=True);cxc_root=a.cxc_source.resolve(strict=True)
    stage=cx.parent;driver=(sdk/'bin/cxc').resolve(strict=True);work=stage/'work'
    discovery=read(a.sdk_discovery.resolve(strict=True))
    need(discovery['accepted'] and discovery['profile']=='native-freestanding-runtime' and
         discovery['driver']==str(driver) and discovery['root']==str(sdk) and discovery['work']['headerFiles']==10,discovery)
    harness=cxc_root/'dev/tests/native_formal_action_receipt.py'
    weak_helper=cxc_root/'dev/tests/native_s40_current_posttoken_weak_inventory.py'
    physical_helper=cx/'tests/cx_s40_native_toml_scalar_cli.py'
    sys.path.insert(0,str(harness.parent));sys.path.insert(0,str(physical_helper.parent))
    from native_formal_action_receipt import ActionLedger
    from native_s40_current_posttoken_weak_inventory import elf,relation
    from cx_s40_native_toml_scalar_cli import physical
    ledger=ActionLedger(a.receipts);d=ledger.directory
    retained_specs=[
        ('cursor',work/'cp160-native-toml-source-cursor-direct','provider','native_toml_source.cpp',4128,False),
        ('lexer',work/'cp161-native-toml-lexer-direct','provider','native_toml_lexer.cpp',32064,False),
        ('scalar',work/'cp160-native-toml-scalar-direct/receipts','scalar','native_toml_scalar.cpp',18568,True),
        ('tree',work/'cp162-native-toml-tree-direct','provider','native_toml_tree.cpp',85208,False),
        ('reader',work/'cp163-native-toml-value-direct/receipts','reader','native_toml_parser_internal.cpp',37672,False),
        ('value',work/'cp163-native-toml-value-direct/receipts','value','native_toml_value.cpp',33224,False)]
    value_receipt=work/'cp163-native-toml-value-direct/receipts'
    prior_value=read(value_receipt/'observation.json')
    need(prior_value['scope']=='native-toml-recursive-value' and prior_value['actualActions']==5 and
         prior_value['target']['rc']==42 and prior_value['target']['checks']==37 and
         prior_value['weakCrossProfileComparisons']==38,prior_value)
    need((cx/'src/native_toml_parser.cpp').stat().st_size==3831 and
         (cx/'tests/native_toml_document.cpp').stat().st_size==7662,'document source extents')
    retained={};dependencies={};observations={}
    def dependency(dep,obj,src):
        facts=read(dep)
        need(facts['accepted'] and facts['complete'] and facts['objectBytes']==obj.stat().st_size,facts)
        paths=set()
        for item in facts['inputs']:
            q=Path(item['path']).resolve(strict=True);st=q.stat()
            need((st.st_dev,st.st_ino,st.st_size)==(item['device'],item['inode'],item['bytes']) and st.st_mtime_ns<=obj.stat().st_mtime_ns,item)
            paths.add(q)
        need(src.resolve() in paths and all(q.is_relative_to(cx) or q.is_relative_to(sdk/'sysroot') for q in paths),paths)
        return paths
    for role,origin,label,source,size,no_eh in retained_specs:
        obj=(origin/(label+'.obj')).resolve(strict=True)
        dep=origin/(label+'.dependencies.json');src=cx/'src'/source
        if role in ('scalar','reader','value'):
            prior=read(origin/'formal-actions.json')['actions'][label]
            need(prior['status']=='observed' and prior['rc']==0,prior)
            argv=prior['argv'][prior['argv'].index(str(driver)):]
            actual=[x for x in prior['outputs'] if x['path']==str(obj)]
            need(len(actual)==1 and all(actual[0][k]==v for k,v in identity(obj).items()),actual)
        else:
            prior=read(origin/'observation.json')
            event=[e for e in prior['events'] if e['label']==label]
            targets=[e for e in prior['events'] if e['label']=='target']
            need(len(event)==1 and len(targets)==1 and event[0]['rc']==0 and targets[0]['rc']==42,event)
            need(prior['physical'][label]['objectBytes']==size,prior['physical'])
            argv=event[0]['argv']
        need(argv[0]==str(driver) and '--sysroot='+str(sdk/'sysroot') in argv and
             '--sdk-component=freestanding-runtime' in argv and '-std=c++23' in argv and
             ('-fno-exceptions' in argv)==no_eh and str(src) in argv and str(obj) in argv and obj.stat().st_size==size,argv)
        need(identity(obj)==prior_value['owners'][role]['object'],(role,identity(obj)))
        dependencies[role]=dependency(dep,obj,src)
        retained[role]=obj
        observations[role]={'retained':True,'origin':str(origin),'actualArgv':argv,'object':identity(obj),
                            'dependencyFiles':len(dependencies[role]),'exceptionProfile':'no-language-eh' if no_eh else 'language-eh'}
    (d/'retained.json').write_text(json.dumps(observations,indent=2)+'\n')
    source_header=cx/'src/native_toml_scalar.hpp'
    need('ScalarResult parse_scalar(std::string_view token) noexcept;' in source_header.read_text(),source_header)
    # Only cross-exception-profile repeated weak definitions require this
    # explicit proof. Compare the actual noexcept scalar provider's weak rows
    # against every other retained/new owner; no waived local roles.
    scalar_weak=elf(retained['scalar'])
    compared=read(value_receipt/'weak-cross-profile.json')
    need(len(compared)==38 and not any(r['different'] or r['literalCandidates'] for r in compared),compared)
    prior_comparisons=len(compared)
    def compare(role,obj):
        other=elf(obj)
        for name in sorted(scalar_weak.keys()&other.keys()):
            difference,aliases=relation(scalar_weak[name],other[name])
            compared.append({'scalar':'scalar','other':role,'name':name,'different':difference,'literalCandidates':aliases})
        (d/'weak-cross-profile.json').write_text(json.dumps(compared,indent=2)+'\n')
        need(not any(r['different'] or r['literalCandidates'] for r in compared),
             [r for r in compared if r['different'] or r['literalCandidates']])
    # The retained six preserve exact CP163 object identities. Its 38
    # real prior cross-profile checks remain evidence; compare only new owners.
    (d/'weak-cross-profile.json').write_text(json.dumps(compared,indent=2)+'\n')

    tracer=Path('/usr/bin/strace').resolve(strict=True)
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH=str(driver.parent))
    base=[driver,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          '--sysroot='+str(sdk/'sysroot'),'-O0','-ffreestanding','-nostdinc','-nostdinc++',
          '--sdk-component=freestanding-runtime','-I',cx/'src']
    def run(label,argv,inputs,outputs,rc=0):
        trace=d/(label+'.trace')
        calls='execve,execveat,connect'+(',mmap,munmap,brk' if label=='target' else '')
        row=ledger.run(label,[tracer,'--kill-on-exit','-f','-qq','-s','8192','-e','trace='+calls,'-o',trace,*argv],
                       inputs=[tracer,driver,harness,weak_helper,physical_helper,a.sdk_discovery.resolve(),*inputs],
                       outputs=[trace,*outputs],expected_rc=rc,timeout=180)
        raw=trace.read_text()
        need(raw.count('execve(')==1 and 'execveat(' not in raw and 'connect(' not in raw and str(argv[0]) in raw,raw)
        return row
    symbols={};objects=dict(retained)
    def symbols_for(obj):
        info=physical(obj)
        strong={r['name'] for r in info['symbols'] if r['binding']==1 and r['type']==2 and 0<r['section']<0xff00}
        imports={r['name'] for r in info['symbols'] if r['binding']==1 and r['section']==0}
        return info,strong,imports,{r['name'] for r in info['relocations']}
    for role,obj in retained.items():symbols[role]=symbols_for(obj)[1:]
    for role,src in [('document',cx/'src/native_toml_parser.cpp'),('fixture',cx/'tests/native_toml_document.cpp')]:
        obj=d/(role+'.obj');dep=d/(role+'.dependencies.json');diag=d/(role+'.diagnostic.json');typed=d/(role+'.typed.json')
        row=run(role,[*base,'--dependency-facts='+str(dep),'--diagnostic-facts='+str(diag),'--typed-facts='+str(typed),'-c',src,'-o',obj],
                [sdk/'sysroot',src,cx/'src/native_toml_parser_internal.hpp',cx/'src/native_toml_parser.hpp',
                 cx/'src/native_toml_tree.hpp',cx/'src/native_toml_lexer.hpp',source_header],[obj,dep,diag,typed])
        try:
            paths=dependency(dep,obj,src);g=read(diag)
            need(g['accepted'] and g['complete'] and not g['diagnosticCount'],g)
            tf=read(typed);need(tf['accepted'] and tf['safety']=='ordinary-native',tf)
            info,strong,imports,relocs=symbols_for(obj)
            (d/(role+'.physical.json')).write_text(json.dumps(info,indent=2)+'\n')
            symbols[role]=(strong,imports,relocs)
            compare(role,obj)
            ledger.observe(role,'observed','actual dependencies, ELF symbol/relocation identities, cross-profile exact weak compatibility')
        except Exception as e:
            ledger.observe(role,'observer-failed',str(e));raise
        objects[role]=obj;observations[role]={'retained':False,'elapsedNs':row['elapsedNs'],'object':identity(obj),
                        'dependencyFiles':len(paths),'strong':sorted(strong),'imports':sorted(imports)}
    edges=[]
    for role,need_owner,fragment in [('document','reader','7advance'),('document','reader','14parse_key_path'),
          ('document','value','11parse_value'),('document','tree','7put_key'),('document','tree','6header'),
          ('document','tree','3add'),('fixture','document','14parse_document'),('fixture','tree','6lookup')]:
        strong,imports,relocs=symbols[role]
        matched=[x for x in imports&relocs&symbols[need_owner][0] if fragment in x]
        need(len(matched)==1,(role,need_owner,fragment,imports))
        edges.append({'caller':role,'provider':need_owner,'symbol':matched[0]})
    (d/'role-edges.json').write_text(json.dumps(edges,indent=2)+'\n')
    for role,obj in retained.items():need(identity(obj)==observations[role]['object'],obj)
    app=d/'document.app';link=d/'link.json'
    row=run('link',[*base,'--linker=cxclinker','--link-facts',link,*objects.values(),'-o',app],list(objects.values()),[app,link])
    proof=read(link)['proof'];need(proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and
                                    proof['executableBytes']==app.stat().st_size,proof)
    ledger.observe('link','observed','same actual retained six plus two fresh objects, exact cross-profile boundary')
    row=run('target',[app],[app],[],42)
    need(not (d/'target.stdout').read_bytes() and not (d/'target.stderr').read_bytes(),app)
    live={};maps=0;releases=0;mapped=0
    raw=(d/'target.trace').read_text()
    for line in raw.splitlines():
        if 'mmap(' in line:
            m=re.search(r'\bmmap\([^,]+,\s*(\d+),.*\)\s+=\s+(0x[0-9a-f]+)',line)
            need(m,line);size,addr=int(m[1]),m[2];need(addr not in live and size>0,line)
            live[addr]=size;maps+=1;mapped+=size
        if 'munmap(' in line:
            m=re.search(r'\bmunmap\((0x[0-9a-f]+),\s*(\d+)\)\s+=\s+0',line)
            need(m and live.pop(m[1])==int(m[2]),line);releases+=1
    need(maps==releases and not live and 'brk(' not in raw,raw)
    ledger.observe('target','observed','six actual integrated document grammar, typed tree, source spans and failure publication groups')
    result={'scope':'native-toml-document-parser','owners':observations,'edges':edges,'weakCrossProfileComparisons':len(compared),'retainedWeakComparisons':prior_comparisons,'newWeakComparisons':len(compared)-prior_comparisons,
            'link':proof,'target':{'elapsedNs':row['elapsedNs'],'rc':42,'checks':6,'maps':maps,'releases':releases,
                                  'mappedBytes':mapped,'outstandingMaps':len(live)},
            'actualActions':4,'actualCompiles':2,'fullConformance':False,'strict':False,'consumerMigrated':False}
    (d/'observation.json').write_text(json.dumps(result,indent=2)+'\n')
    print('ACTUAL_NATIVE_TOML_DOCUMENT_PASS')
if __name__=='__main__':main()
