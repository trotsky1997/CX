#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Three real C++ TUs: CMake public/private interfaces -> CX BMI graph/archive/app."""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx',type=Path,required=True)
    parser.add_argument('--cxc',type=Path,required=True)
    parser.add_argument('--baseline-cx',type=Path)
    parser.add_argument('--schema',action='store_true')
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    if os.name!='posix':parser.error('this focused acceptance currently uses native Linux')
    root=Path(__file__).resolve().parents[1]
    cx,cxc=args.cx.resolve(strict=True),args.cxc.resolve(strict=True)
    baseline=args.baseline_cx.resolve(strict=True) if args.baseline_cx else None
    arena=Path(tempfile.mkdtemp(prefix='cx_migrate_modules_',dir='/var/tmp'))
    empty=arena/'empty-path';empty.mkdir()
    env={'PATH':str(empty),'HOME':str(arena),'CX_CXC':str(cxc),
         'LD_LIBRARY_PATH':str(cxc.parents[1]/'lib64'),'CX_LINUX_MODE':'host-glibc',
         'CX_SDK_STORE':str(arena/'sdks'),'CX_TARGET_STORE':str(arena/'targets'),
         'TMPDIR':str(arena),'TMP':str(arena),'TEMP':str(arena),
         'SOURCE_DATE_EPOCH':'1797120000','TZ':'UTC','LANG':'C','LC_ALL':'C','NO_COLOR':'1'}
    pins={str(p):sha(p) for p in [cx,cxc,*([baseline] if baseline else [])]}
    report={'format':'cx.migration-named-modules/1','ok':False,'arena':str(arena),
            'fixtureSha256':sha(__file__),'producerBefore':pins,'calls':[],'checks':[],
            'scope':'Static upstream frontend; actual three-TU CXC P1689/BMI/archive/app path. Explicit CXC and host OS assembler/linker/archiver; no upstream project build or complete CMake conformance claim.'}
    validator=None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema=json.loads((root/'schema/automation.schema.json').read_bytes())
        Draft202012Validator.check_schema(schema);validator=Draft202012Validator(schema)
        module_validator=Draft202012Validator({'$ref':'#/$defs/migrationModuleSetUse','$defs':schema['$defs']})
        report['automationSchemaSha256']=sha(root/'schema/automation.schema.json')

    def save():
        args.out.parent.mkdir(parents=True,exist_ok=True)
        report.update(callCount=len(report['calls']),checkCount=len(report['checks']))
        args.out.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    def check(ok,label):
        report['checks'].append({'name':label,'ok':bool(ok)});save()
        if not ok:raise RuntimeError(label)
    def call(label,cwd,*argv,status=0,code=None,build=False,program=cx):
        command=[str(program),*map(str,argv),'--json']
        chosen=dict(env,PATH=str(cxc.parent)+':/usr/bin:/bin',CX_CXX=str(cxc)) if build else env
        p=subprocess.run(command,cwd=cwd,env=chosen,capture_output=True,text=True,encoding='utf-8',timeout=240)
        row={'label':label,'argv':command,'cwd':str(cwd),'exitCode':p.returncode,'stdout':p.stdout,'stderr':p.stderr,'path':chosen['PATH']}
        report['calls'].append(row);save();print(label,flush=True)
        row['response']=json.loads(p.stdout)
        if validator:validator.validate(row['response']);row['schemaValidated']=True
        check(p.returncode==status,label+' expected exit')
        if code:check(row['response']['error']['code']==code,label+' explicit error code')
        save();return row['response']
    try:
        source=arena/'source';shutil.copytree(root/'examples/migration/cmake-cxx-modules',source)
        source_before={str(p):sha(p) for p in source.rglob('*') if p.is_file()}
        if baseline:call('baseline-unrepresented-modules',source,'migrate','cmake','--config','Release',program=baseline,status=1,code='migration-file-set')
        ir=call('module-ir',source,'migrate','cmake','--config','Release')
        targets={t['name']:t for t in ir['builds'][0]['configs'][0]['targets']}
        library=targets['calc'];native=library['config']['native']
        check(native['moduleInterfaces']=={'lib/math.cppm':'PUBLIC'} and native['modules'],
              'typed source-to-visibility contract without guessed module names')
        check({u['file'] for u in library['sources']}=={'lib/math.cppm'} and not library['auxiliary'],
              'module interfaces are compiled C++ sources rather than headers or auxiliary data')
        check(targets['app']['config']['native']['moduleInterfaces']=={'app/detail.cppm':'PRIVATE'} and targets['app']['dependencies']==['calc'],
              'ordinary import consumer shares module graph with explicit dependency')
        uses=[u for t in targets.values() for u in t['uses'] if u.get('kind')=='CXX_MODULES' and not u['interfaceUsage']]
        check({u['scope'] for u in uses}=={'PRIVATE','PUBLIC'} and
              {u['origin']['file'] for u in uses}=={'lib/CMakeLists.txt','CMakeLists.txt'},
              'type, declaration location, base directories and scope retained')
        if validator:
            broken=copy.deepcopy(uses[0]);broken['scope']='INTERFACE'
            check(bool(list(module_validator.iter_errors(broken))),'schema rejects unsupported module interface scope')
        candidate=arena/'candidate'
        call('module-export',source,'migrate','cmake','--config','Release','--out',candidate)
        cold=call('three-tu-cold-build',candidate,'build','--package','app','--release','--offline','--rebuild','-j2',build=True)
        units=cold['units']
        check(cold['compiled']==3 and cold['cached']==0 and len(units)==3,'actual cold build compiles exactly three translation units')
        check(all('-O3' in u['arguments'] and '-O2' not in u['arguments'] and
                  u['arguments'].count('-DNDEBUG')==1 for u in units),
              'explicit native Release options retain their exact optimization and macro semantics')
        by_module={u['module']:u for u in units}
        check(set(by_module)=={'','calc','app.detail'} and by_module['app.detail']['imports']==['calc'] and by_module['']['imports']==['app.detail'],
              'compiler-derived module names/import edges drive BMI schedule')
        report['compilerScans']=[]
        for u in units:
            object_file=Path(u['object']);ddi=Path(str(object_file)+'.ddi')
            check(object_file.is_file() and ddi.is_file(),'actual object and retained P1689 report '+u['label'])
            report['compilerScans'].append({'source':u['source'],'sourceSha256':sha(u['source']),'object':str(object_file),'objectSha256':sha(object_file),'p1689':str(ddi),'p1689Sha256':sha(ddi),'data':json.loads(ddi.read_bytes())})
        check(Path(cold['outputs']['app']).is_file() and {'calc','app'}<=set(cold['linkDetails']),
              'real archive and application both linked through normal receipt pipeline')
        warm=call('three-tu-warm-build',candidate,'build','--package','app','--release','--offline','-j2',build=True)
        check(warm['compiled']==0 and warm['cached']==3 and all(u['cached'] for u in warm['units']),
              'warm module graph reuses verified objects and BMIs')
        check(call('module-run',candidate,'run','--package','app','--release','--offline','-j2',build=True)['exitCode']==0,
              'migrated import consumer actually runs and returns zero')
        verified=call('module-verify',source,'migrate','verify',candidate,'--allow-build','-j2',build=True)
        check(verified['canStage'] and set(verified['profiles']['Release']['outputs'])=={'calc','app'},
              'normal migration verify sees library archive and final executable')
        declaration=candidate/'cx-members/calc/cx.toml';original=declaration.read_bytes()
        text=original.decode();check(text.count('"PUBLIC"')==1,'private-scope control changes one explicit declaration')
        declaration.write_text(text.replace('"PUBLIC"','"PRIVATE"'))
        call('private-interface-refused',candidate,'build','--package','app','--release','--offline','-j2',build=True,status=1,code='private')
        declaration.write_bytes(original)
        interface=candidate/'lib/math.cppm';original=interface.read_bytes()
        interface.write_text('int ordinary_function() { return 42; }\n')
        call('non-interface-declaration-refused',candidate,'build','--package','app','--release','--offline','-j2',build=True,status=1,code='module')
        interface.write_bytes(original)
        declaration=candidate/'cx-members/app/cx.toml';original=declaration.read_bytes()
        text=original.decode();check(text.count('"app/detail.cppm" = "PRIVATE"')==1,'undeclared-provider control changes one interface declaration')
        declaration.write_text(text.replace('"app/detail.cppm" = "PRIVATE"',''))
        call('undeclared-provider-refused',candidate,'build','--package','app','--release','--offline','-j2',build=True,status=1,code='module')
        declaration.write_bytes(original)
        project=arena/'public-requires-private';project.mkdir()
        (project/'CMakeLists.txt').write_text('project(refused LANGUAGES CXX)\nset(CMAKE_CXX_STANDARD 23)\nadd_library(bad STATIC)\ntarget_sources(bad PUBLIC FILE_SET CXX_MODULES FILES public.cppm PRIVATE FILE_SET internal TYPE CXX_MODULES FILES private.cppm)\n')
        (project/'public.cppm').write_text('export module bad;\nimport bad.detail;\nexport int answer() { return detail_value(); }\n')
        (project/'private.cppm').write_text('export module bad.detail;\nexport int detail_value() { return 42; }\n')
        invalid=arena/'public-requires-private-candidate'
        call('public-private-static-ir',project,'migrate','cmake','--config','Release','--out',invalid)
        refused=call('public-requires-private-refused',invalid,'build','--package','bad','--release','--offline','-j2',build=True,status=1,code='private')
        check('provided by a private source' in refused['error']['message'],'same-target PUBLIC to PRIVATE dependency refused before code generation')
        for name,addition in [
            ('interface-scope','target_sources(calc INTERFACE FILE_SET exported TYPE CXX_MODULES FILES lib/math.cppm)\n'),
            ('module-install-export','install(TARGETS calc EXPORT CalcTargets FILE_SET CXX_MODULES DESTINATION lib)\n')]:
            project=arena/name;shutil.copytree(source,project)
            with (project/'CMakeLists.txt').open('a') as f:f.write(addition)
            call(name,project,'migrate','cmake','--config','Release',status=1,code='migration-file-set')
        check(all(sha(p)==d for p,d in source_before.items()),'original upstream project bytes preserved')
        check(all(sha(p)==d for p,d in pins.items()),'all fixed producer pins unchanged')
        report.update(ok=True,producerAfter={p:sha(p) for p in pins})
        save();print(json.dumps({'ok':True,'calls':report['callCount'],'checks':report['checkCount'],'out':str(args.out)}))
    except BaseException as e:
        report['failure']=str(e);save();raise


if __name__=='__main__':main()
