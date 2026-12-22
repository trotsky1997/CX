#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Two focused module links: SDK objects and app -> static A -> static B."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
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
    parser.add_argument('--strace',type=Path,default=Path('/usr/bin/strace'))
    parser.add_argument('--schema',action='store_true')
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    if os.name!='posix':parser.error('focused native Linux acceptance')
    root=Path(__file__).resolve().parents[1]
    cx,cxc,trace=args.cx.resolve(strict=True),args.cxc.resolve(strict=True),args.strace.resolve(strict=True)
    baseline=args.baseline_cx.resolve(strict=True) if args.baseline_cx else None
    arena=Path(tempfile.mkdtemp(prefix='cx_module_link_controls_',dir='/var/tmp'))
    empty=arena/'empty-path';empty.mkdir()
    env={'PATH':str(empty),'HOME':str(arena),'CX_CXC':str(cxc),
         'LD_LIBRARY_PATH':str(cxc.parents[1]/'lib64'),'CX_LINUX_MODE':'host-glibc',
         'CX_SDK_STORE':str(arena/'sdks'),'CX_TARGET_STORE':str(arena/'targets'),
         'TMPDIR':str(arena),'TMP':str(arena),'TEMP':str(arena),
         'SOURCE_DATE_EPOCH':'1797120000','TZ':'UTC','LANG':'C','LC_ALL':'C','NO_COLOR':'1'}
    pins={str(f):sha(f) for f in [cx,cxc,trace,*([baseline] if baseline else [])]}
    report={'format':'cx.migration-module-link-controls/1','ok':False,'arena':str(arena),
            'producerBefore':pins,'fixtureSha256':sha(__file__),'calls':[],'checks':[],
            'scope':'Two native Linux link controls only. Explicit CXC plus host assembler/linker/archiver; no upstream project build, full suite, whole CX build or hermetic release claim.'}
    validator=None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema=json.loads((root/'schema/automation.schema.json').read_bytes())
        Draft202012Validator.check_schema(schema);validator=Draft202012Validator(schema)
        report['automationSchemaSha256']=sha(root/'schema/automation.schema.json')
    def save():
        report.update(callCount=len(report['calls']),checkCount=len(report['checks']))
        args.out.parent.mkdir(parents=True,exist_ok=True)
        args.out.write_text(json.dumps(report,indent=2)+'\n')
    def check(ok,label):
        report['checks'].append({'name':label,'ok':bool(ok)});save()
        if not ok:raise RuntimeError(label)
    def call(label,cwd,*argv,program=cx,build=False,reject=False):
        command=[str(program),*map(str,argv),'--json'];log=arena/(label+'.execve.log')
        actual=[str(trace),'-f','-qq','-s','1048576','-e','trace=execve','-o',str(log),*command] if build else command
        chosen=dict(env,PATH=str(cxc.parent)+':/usr/bin:/bin',CX_CXX=str(cxc)) if build else env
        proc=subprocess.run(actual,cwd=cwd,env=chosen,capture_output=True,text=True,timeout=900)
        row={'label':label,'argv':command,'actualArgv':actual,'cwd':str(cwd),'exitCode':proc.returncode,
             'stdout':proc.stdout,'stderr':proc.stderr,'path':chosen['PATH']}
        report['calls'].append(row);save();print(label,flush=True)
        row['response']=json.loads(proc.stdout)
        if validator:validator.validate(row['response']);row['schemaValidated']=True
        if build:
            executions=[]
            for line in log.read_text().splitlines():
                match=re.search(r'execve\(("(?:[^"\\]|\\.)*"), (\[.*?\]),',line)
                if match:executions.append({'program':json.loads(match[1]),'argv':json.loads(match[2]),'raw':line})
            row.update(trace=str(log),traceSha256=sha(log),executions=executions)
            check(not any(Path(e['program']).name in {'cmake','ninja','lua','luajit','xmake'} for e in executions),label+' no upstream interpreter')
        check(proc.returncode!=0 if reject else proc.returncode==0,label+' expected exit')
        save();return row
    def links(row):
        return [e for e in row['executions'] if (e['program']==str(cxc) and '-o' in e['argv'] and '-E' not in e['argv'] and '-c' not in e['argv']) or Path(e['program']).name=='ar']
    try:
        source=arena/'std-source';shutil.copytree(root/'examples/migration/cmake-cxx-modules',source)
        (source/'lib/math.cppm').write_text('export module calc;\nimport std;\nimport cx.testing;\nexport int answer() { std::vector<int> values{20,22}; return std::accumulate(values.begin(), values.end(), 0); }\n')
        candidate=arena/'std-candidate'
        call('std-export',source,'migrate','cmake','--config','Release','--out',candidate)
        if baseline:
            before=call('baseline-std-build',candidate,'build','--package','app','--release','--offline','-j2',program=baseline,build=True)
            check(not {'std','cx.testing'}.intersection(before['response']['linkDetails']['app']['units']),
                  'old candidate omits SDK objects although this fixed SDK example links successfully')
            report['baselineScope']='Actual old build succeeds on this SDK; no runtime/link failure is claimed. Its SDK provider object omission is observed directly.'
        fixed=call('std-provider-build',candidate,'build','--package','app','--release','--offline','--rebuild','-j2',build=True)
        data=fixed['response'];sdk=[u for u in data['units'] if u['package']=='@std']
        check({u['module'] for u in sdk}=={'std','cx.testing'},'actual standard and builtin providers in compiler graph')
        check({'std','cx.testing'}<=set(data['linkDetails']['app']['units']) and not {'std','cx.testing'}.intersection(data['linkDetails']['calc']['units']),
              'SDK providers in final app and not each archive')
        actual=links(fixed);app=next(e for e in actual if e['program']==str(cxc))
        for u in sdk:check(app['argv'].count(u['object'])==1,'app argv contains SDK provider exactly once: '+u['module'])
        archive=next(e for e in actual if Path(e['program']).name=='ar')
        check(all(u['object'] not in archive['argv'] for u in sdk),'archive argv excludes every SDK provider')
        report['stdLinks']=actual
        check(call('std-provider-run',candidate,'run','--package','app','--release','--offline','-j2',build=True)['response']['exitCode']==0,
              'actual import std/builtin consumer runs and returns zero')
        source=arena/'transitive-source';source.mkdir()
        cmake='project(transitive LANGUAGES CXX)\nset(CMAKE_CXX_STANDARD 23)\nset(CMAKE_CXX_EXTENSIONS OFF)\nadd_library(b STATIC b.cpp)\nadd_library(a STATIC)\ntarget_sources(a PUBLIC FILE_SET CXX_MODULES FILES a.cppm)\ntarget_link_libraries(a PRIVATE b)\nadd_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE a)\n'
        (source/'CMakeLists.txt').write_text(cmake)
        (source/'b.hpp').write_text('#pragma once\nint base_value();\n')
        (source/'b.cpp').write_text('#include "b.hpp"\nint base_value() { return 40; }\n')
        (source/'a.cppm').write_text('module;\n#include "b.hpp"\nexport module transitive_a;\nexport int answer() { return base_value() + 2; }\n')
        (source/'main.cpp').write_text('import transitive_a;\nint main() { return answer() == 42 ? 0 : 1; }\n')
        ir=call('transitive-ir',source,'migrate','cmake','--config','Release')['response']
        targets={t['name']:t for t in ir['builds'][0]['configs'][0]['targets']}
        check(targets['app']['dependencies']==['a','b'] and targets['app']['linkOrder']==['a','b'] and targets['a']['dependencies']==['b'],
              'IR closes app -> A -> B while user app declares only A')
        candidate=arena/'transitive-candidate'
        call('transitive-export',source,'migrate','cmake','--config','Release','--out',candidate)
        built=call('transitive-build',candidate,'build','--package','app','--release','--offline','-j2',build=True)
        data=built['response'];actual=links(built);app=next(e for e in actual if e['program']==str(cxc))
        archives=[e for e in actual if Path(e['program']).name=='ar']
        check(len(archives)==2 and all(len([x for x in e['argv'][3:] if x.endswith('.o')])==1 for e in archives),
              'each archive contains only its owned translation unit')
        check([Path(x).name for x in app['argv'] if x.endswith('.a')][:2]==['liba.a','libb.a'] and data['linkDetails']['app']['orderedLibraries']==['a','b'],
              'actual app argv links A before transitive B')
        report['transitiveLinks']=actual
        check(call('transitive-run',candidate,'run','--package','app','--release','--offline','-j2',build=True)['response']['exitCode']==0,
              'actual three-TU transitive consumer runs and returns zero')
        check(all(sha(f)==d for f,d in pins.items()),'producer bytes unchanged')
        check(sha(__file__)==report['fixtureSha256'],'fixture stable')
        report.update(ok=True,producerAfter={f:sha(f) for f in pins});save()
        print(json.dumps({'ok':True,'calls':report['callCount'],'checks':report['checkCount'],'out':str(args.out)}))
    except BaseException as e:report['failure']=str(e);save();raise


if __name__=='__main__':main()
