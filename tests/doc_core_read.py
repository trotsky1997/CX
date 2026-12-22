#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Four offline lexical lookups for the immutable Core0.7 read header catalogue."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx',type=Path,required=True)
    parser.add_argument('--tmp',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--schema',action='store_true')
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    args.tmp.mkdir(parents=True,exist_ok=True)
    project=Path(tempfile.mkdtemp(prefix='core-read-docs-',dir=args.tmp)).resolve()
    (project/'cx.toml').write_text('[package]\nname="read-docs"\nversion="0.1.0"\ncpp=23\n')
    cx=args.cx.resolve(strict=True);pin=sha(cx)
    header=root/'support/cx/core/read.hpp';header_pin=sha(header)
    catalogue=(root/'src/doc_core.hpp').read_text()
    symbols={'cx::io::read_bytes','cx::io::read_text','cx::io::ReadOptions','cx::io::ReadError',
             'cx::io::ReadFailure','cx::io::default_read_max_bytes'}
    entries=re.findall(r'\{"([^"]+)", "read.hpp", "([0-9a-f]{64})", "([^"]+)", "([^"]+)"\}',catalogue)
    assert symbols<={e[0] for e in entries}
    assert len(entries)==12 and all(e[1]==header_pin and e[2]=='0.7.0' and e[3] for e in entries)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
    env.update(PATH='',CX_CXC=str(project/'absent-cxc'),CX_CXX=str(project/'absent-cxx'),
               CX_SCANNER=str(project/'absent-scanner'),CX_CURL=str(project/'absent-curl'),
               CX_CPPREFERENCE='',ALL_PROXY='http://127.0.0.1:1',NO_PROXY='',NO_COLOR='1')
    report={'format':'cx.core-read-reference-focused/1','ok':False,'project':str(project),
            'binary':str(cx),'binarySha256':pin,'readHeaderSha256':header_pin,
            'catalogueEntries':len(entries),'catalogueSymbols':sorted(symbols),'calls':[],
            'scope':'Four offline JSON queries in an empty project, compiler/scanner/curl unavailable and PATH empty. Source-text signatures/positions plus maintained hash-bound summaries; no AST/type-resolution/compiler/runtime safety or whole-platform claim.'}
    validator=None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema=json.loads((root/'schema/automation.schema.json').read_bytes())
        Draft202012Validator.check_schema(schema);validator=Draft202012Validator(schema)
        report['automationSchemaSha256']=sha(root/'schema/automation.schema.json')
    def save():
        args.out.parent.mkdir(parents=True,exist_ok=True)
        args.out.write_text(json.dumps(report,indent=2)+'\n')
    try:
        for symbol,kind,token in [('cx::io::read_bytes','FunctionTemplate','read_bytes('),
                                  ('cx::io::read_text','FunctionTemplate','read_text('),
                                  ('cx::io::ReadError','ClassTemplate','struct ReadError'),
                                  ('cx::io::ReadError::utf8Offset','Field','utf8Offset;')]:
            argv=[str(cx),'doc','reference',symbol,'--offline','--json']
            proc=subprocess.run(argv,cwd=project,env=env,capture_output=True,text=True,timeout=30)
            row={'argv':argv,'cwd':str(project),'exitCode':proc.returncode,'stdout':proc.stdout,'stderr':proc.stderr}
            report['calls'].append(row);save()
            assert proc.returncode==0,proc.stdout+proc.stderr
            data=json.loads(proc.stdout);row['response']=data
            if validator:validator.validate(data);row['schemaValidated']=True
            assert data['status']=='found' and data['offline'] and not data['compilerUsed'] and not data['networkUsed']
            assert not data['ambiguous'] and not data.get('truncated',False)
            matches=[m for m in data['matches'] if m['qualified']==symbol]
            assert len(matches)==1 and matches[0]['kind']==kind,(symbol,matches)
            item=matches[0];source=Path(item['file']);core=item['coreReference']
            assert core['availableSince']=='0.7.0' and core['header']=='<cx/core/read.hpp>'
            assert sha(source)==core['headerSha256']==header_pin
            assert core['summaryOrigin']=='maintained-source-catalog' and core['signatureOrigin']=='lexical-source'
            assert core['summary'] and item['signature'] and item['sources'][0]['jump']['kind']=='file'
            assert item['evidence']=='source-text' and item['extraction']=='lexical'
            lines=source.read_text().splitlines()
            assert token in lines[item['line']-1],(symbol,item['line'],lines[item['line']-1])
            if kind=='FunctionTemplate':assert 'Reader' in item['signature'] and 'ReadOptions' in item['signature']
            if kind=='Field':assert 'optional' in item['signature'] and 'Function' not in item['kind']
            print(symbol,kind,item['line'],flush=True)
        assert sha(cx)==pin and sha(header)==header_pin
        report.update(ok=True,inputsUnchanged=True,callCount=len(report['calls']));save()
        print(json.dumps({'ok':True,'calls':len(report['calls']),'report':str(args.out)}))
    except BaseException as error:report['failure']=str(error);save();raise


if __name__=='__main__':main()
