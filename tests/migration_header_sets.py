#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Focused static CMake HEADERS lowering and an actual migrated app/library."""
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
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx', type=Path, required=True)
    parser.add_argument('--cxc', type=Path, required=True)
    parser.add_argument('--baseline-cx', type=Path)
    parser.add_argument('--schema', action='store_true')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    if os.name != 'posix':
        parser.error('this focused acceptance currently uses native Linux')
    root = Path(__file__).resolve().parents[1]
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    baseline = args.baseline_cx.resolve(strict=True) if args.baseline_cx else None
    arena = Path(tempfile.mkdtemp(prefix='cx_header_sets_', dir='/var/tmp'))
    empty = arena/'empty-path'; empty.mkdir()
    env = {'PATH':str(empty), 'HOME':str(arena), 'CX_CXC':str(cxc),
           'LD_LIBRARY_PATH':str(cxc.parents[1]/'lib64'), 'CX_LINUX_MODE':'host-glibc',
           'CX_SDK_STORE':str(arena/'sdks'), 'CX_TARGET_STORE':str(arena/'targets'),
           'TMPDIR':str(arena), 'TMP':str(arena), 'TEMP':str(arena),
           'SOURCE_DATE_EPOCH':'1797120000', 'TZ':'UTC', 'LANG':'C', 'LC_ALL':'C', 'NO_COLOR':'1'}
    pins = {str(p):sha(p) for p in [cx,cxc,*([baseline] if baseline else [])]}
    report = {'format':'cx.migration-header-sets/1','ok':False,'arena':str(arena),
              'fixtureBeforeSha256':sha(__file__),'producerBefore':pins,'calls':[],'checks':[],
              'scope':'Static upstream interpretation; only migrated candidate compiles using explicit CXC and host OS as/ld. No upstream CMake/Ninja/xmake invocation; not full CMake or hermetic release conformance.'}
    validator = None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema = json.loads((root/'schema/automation.schema.json').read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
        use_validator = Draft202012Validator({'$ref':'#/$defs/migrationHeaderSetUse','$defs':schema['$defs']})
        report['automationSchemaSha256'] = sha(root/'schema/automation.schema.json')

    def save():
        args.out.parent.mkdir(parents=True, exist_ok=True)
        report.update(callCount=len(report['calls']), checkCount=len(report['checks']))
        args.out.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')

    def check(ok, label):
        report['checks'].append({'name':label,'ok':bool(ok)}); save()
        if not ok:
            raise RuntimeError(label)

    def call(label, cwd, *arguments, status=0, program=cx, build=False):
        argv = [str(program),*map(str,arguments),'--json']
        chosen = dict(env,PATH=str(cxc.parent)+':/usr/bin:/bin',CX_CXX=str(cxc)) if build else env
        proc = subprocess.run(argv,cwd=cwd,env=chosen,capture_output=True,text=True,encoding='utf-8',timeout=240)
        row = {'label':label,'argv':argv,'cwd':str(cwd),'exitCode':proc.returncode,
               'stdout':proc.stdout,'stderr':proc.stderr,'path':chosen['PATH']}
        report['calls'].append(row);save();print(label,flush=True)
        row['response'] = json.loads(proc.stdout)
        if validator:
            validator.validate(row['response']);row['schemaValidated']=True
        check(proc.returncode==status,label+' expected status')
        save()
        return row['response']

    def targets(data, index=0):
        return {t['name']:t for t in data['builds'][0]['configs'][index]['targets']}

    def includes(target):
        return target['config']['native'].get('common',{}).get('includes',[])

    try:
        # Keep a compact independently observable before-case: no property assertions.
        mini = arena/'default-base';(mini/'lib').mkdir(parents=True)
        (mini/'CMakeLists.txt').write_text('project(before LANGUAGES CXX)\nadd_subdirectory(lib)\nadd_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE answer)\n')
        (mini/'main.cpp').write_text('#include "api.hpp"\nint main() { return answer() == 42 ? 0 : 1; }\n')
        (mini/'lib/CMakeLists.txt').write_text('add_library(answer STATIC answer.cpp header_impl.cpp)\ntarget_sources(answer PUBLIC FILE_SET HEADERS FILES api.hpp header_impl.cpp)\n')
        (mini/'lib/api.hpp').write_text('int answer();\n')
        (mini/'lib/header_impl.cpp').write_text('inline constexpr int unused_header_value = 1;\n')
        (mini/'lib/answer.cpp').write_text('#include "api.hpp"\nint answer() { return 42; }\n')
        if baseline:
            before=targets(call('baseline-default-base',mini,'migrate','cmake','--config','Release',program=baseline))
            check('lib' not in includes(before['app']) and len(before['answer']['sources'])==2,
                  'old binary reproduces absent default include directory and incorrectly compiled header .cpp')
        after=targets(call('default-base',mini,'migrate','cmake','--config','Release'))
        check('lib' in includes(after['app']) and len(after['answer']['sources'])==1,
              'default BASE_DIRS and HEADER_FILE_ONLY are effective')

        source=arena/'source';shutil.copytree(root/'examples/migration/cmake-header-sets',source)
        data=call('header-sets-static-matrix',source,'migrate','cmake')
        check(len(data['builds'][0]['configs'])==2,'static Debug and Release graph remain available')
        for index, config in enumerate(data['builds'][0]['configs']):
            graph=targets(data,index); app,lib=graph['app'],graph['answer']
            check([u['file'] for u in lib['sources']]==['lib/answer.cpp'] and
                  [u['file'] for u in app['sources']]==['app/main.cpp'],
                  config['name']+' only ordinary translation units compile')
            check([u['file'] for u in graph['scope_probe']['sources']]==['lib/header_impl.cpp'],
                  config['name']+' file-set source properties do not leak to independent root directory')
            check('lib' in includes(lib) and 'lib/private' in includes(lib) and
                  'consumer' not in includes(lib),config['name']+' own PUBLIC/PRIVATE includes')
            check('lib' in includes(app) and 'consumer' in includes(app) and
                  'lib/private' not in includes(app),config['name']+' consumer PUBLIC/INTERFACE includes')
            uses={u['fileSet']:u for u in app['uses'] if 'fileSet' in u}
            check(set(uses)=={'HEADERS','consumer','config'} and
                  uses['HEADERS']['baseDirectories']==['lib'] and
                  uses['HEADERS']['files']==['lib/api.hpp','lib/header_impl.cpp','lib/extra.hpp'] and
                  all(u['interfaceUsage'] and u['owner']=='answer' for u in uses.values()),
                  config['name']+' named sets and later declaration retain provenance and original base')
            generated='cx-generated/'+config['name']+'/config.hpp'
            check(uses['config']['files']==[generated] and generated in app['auxiliary'] and
                  'lib/header_impl.cpp' in app['auxiliary'],config['name']+' generated and unusual-suffix auxiliary inputs survive')
        if validator:
            use=next(u for u in targets(data)['app']['uses'] if 'fileSet' in u)
            for name,value in [('kind','CXX_MODULES'),('scope','UNKNOWN'),('interfaceUsage','yes')]:
                broken=copy.deepcopy(use);broken[name]=value
                check(bool(list(use_validator.iter_errors(broken))),'typed file-set schema rejects invalid '+name)

        candidate=arena/'candidate'
        exported=call('header-sets-export',source,'migrate','cmake','--config','Release','--out',candidate)
        check((candidate/'lib/header_impl.cpp').read_bytes()==(source/'lib/header_impl.cpp').read_bytes(),
              'header-only .cpp copied as data into standalone candidate')
        verified=call('header-sets-verify',source,'migrate','verify',candidate,'--allow-build','--allow-tests','-j1',build=True)
        check(verified['canStage'] and all(p['build']=='pass' for p in verified['profiles'].values()),
              'migrated library and application actually compile')
        check(call('header-sets-run',candidate,'run','--package','app','--release','--offline','-j1',build=True)['exitCode']==0,
              'standalone migrated user application actually runs')
        check((source/'CMakeLists.txt').is_file() and not (source/'cx.toml').exists(),
              'verification and candidate execution preserve upstream source project')

        negatives={
            'unsupported-type':'add_library(a STATIC main.cpp)\ntarget_sources(a PUBLIC FILE_SET modules TYPE CXX_MODULES FILES main.hpp)\n',
            'interface-private':'add_library(a INTERFACE)\ntarget_sources(a PRIVATE FILE_SET HEADERS FILES main.hpp)\n',
            'nested-bases':'add_library(a STATIC main.cpp)\ntarget_sources(a PUBLIC FILE_SET HEADERS BASE_DIRS . FILES main.hpp)\ntarget_sources(a PUBLIC FILE_SET HEADERS BASE_DIRS sub FILES sub/inside.hpp)\n',
            'file-outside-base':'add_library(a STATIC main.cpp)\ntarget_sources(a PUBLIC FILE_SET HEADERS BASE_DIRS sub FILES main.hpp)\n',
        }
        for name,body in negatives.items():
            project=arena/name;(project/'sub').mkdir(parents=True)
            (project/'CMakeLists.txt').write_text('project(refused LANGUAGES CXX)\n'+body)
            (project/'main.cpp').write_text('int value() { return 1; }\n')
            (project/'main.hpp').write_text('#pragma once\n')
            (project/'sub/inside.hpp').write_text('#pragma once\n')
            result=call(name,project,'migrate','cmake','--config','Release',status=1)
            check(result['error']['code']=='migration-file-set',name+' has explicit source-located refusal')
        check(all(sha(p)==d for p,d in pins.items()),'producer bytes unchanged')
        check(sha(__file__)==report['fixtureBeforeSha256'],'fixture unchanged during run')
        report.update(ok=True,producerAfter={p:sha(p) for p in pins})
        save();print(json.dumps({'ok':True,'calls':report['callCount'],'checks':report['checkCount'],'out':str(args.out)}))
    except BaseException as error:
        report['failure']=str(error);save();raise


if __name__ == '__main__':
    main()
