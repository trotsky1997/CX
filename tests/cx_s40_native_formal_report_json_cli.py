#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected Native bounded formal report reader, ordinary and separate Strict control."""
import argparse
import json
import os
import re
import struct
import sys
from pathlib import Path


def need(ok, info):
    if not ok: raise AssertionError(info)


def read(path):return json.loads(path.read_text())


def elf(path,typ):
    data=path.read_bytes()
    need(len(data)>=64 and data[:6]==b'\x7fELF\x02\x01' and struct.unpack_from('<HH',data,16)==(typ,62),path)
    return len(data)


EXEC=re.compile(r'^\s*\d+\s+\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$')
MAP=re.compile(r'^\s*\d+\s+\d+\.\d+\s+mmap\([^,]*,\s*(\d+),.*\)\s+=\s+(.*)$')
UNMAP=re.compile(r'^\s*\d+\s+\d+\.\d+\s+munmap\((0x[0-9a-fA-F]+),\s*(\d+)\)\s+=\s+0$')
READ=re.compile(r'^\s*\d+\s+\d+\.\d+\s+read\((\d+)<([^>]+)>,.*\)\s+=\s+(\d+)$')
OPEN=re.compile(r'^\s*\d+\s+\d+\.\d+\s+open(?:at)?\(.*\)\s+=\s+(\d+)<([^>]+)>$')
CLOSE=re.compile(r'^\s*\d+\s+\d+\.\d+\s+close\((\d+)<([^>]+)>\)\s+=\s+0$')


def actual_exec(trace,expected):
    raw=trace.read_text(errors='strict')
    rows=[Path(m[1]).resolve(strict=True) for line in raw.splitlines() if (m:=EXEC.match(line))]
    need(rows==[expected],rows)
    need(not re.search(r'\b(?:connect|execveat)\(',raw),raw)
    return raw


def target_ledger(raw,report):
    live={};maps=[];releases=[];peak=0;bytes_read=0;opens=[];closes=[]
    for line in raw.splitlines():
        m=MAP.match(line)
        if m:
            extent=int(m[1]);result=m[2]
            need(result.startswith('0x'),line)
            address=int(result.split()[0],16);need(address not in live,line)
            live[address]=extent;maps.append({'address':address,'bytes':extent})
            peak=max(peak,sum(live.values()));continue
        m=UNMAP.match(line)
        if m:
            address=int(m[1],16);extent=int(m[2]);need(live.pop(address,None)==extent,line)
            releases.append({'address':address,'bytes':extent});continue
        m=OPEN.match(line)
        if m:
            need(Path(m[2]).resolve()==report and 'O_RDONLY' in line,line)
            opens.append(int(m[1]));continue
        m=READ.match(line)
        if m:
            need(Path(m[2]).resolve()==report and int(m[1]) in opens,line)
            bytes_read+=int(m[3]);continue
        m=CLOSE.match(line)
        if m:
            need(Path(m[2]).resolve()==report,line);closes.append(int(m[1]))
    need(not live and len(maps)==len(releases)>0,(len(maps),len(releases),live))
    need(sum(x['bytes'] for x in maps)==sum(x['bytes'] for x in releases),releases)
    need(0<peak<=96*1024*1024,peak)
    need(len(opens)==1 and closes==opens and bytes_read==report.stat().st_size,(opens,closes,bytes_read))
    need(not re.search(r'\b(?:mremap|brk|write|connect|clone|clone3)\(',raw),raw)
    return {'maps':maps,'releases':releases,'mappedBytes':sum(x['bytes'] for x in maps),
            'releasedBytes':sum(x['bytes'] for x in releases),'peakMappedBytes':peak,
            'reportReadBytes':bytes_read,'reportOpenCount':len(opens),'reportCloseCount':len(closes)}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxc',type=Path,required=True)
    p.add_argument('--cxc-source',type=Path,required=True)
    p.add_argument('--report',type=Path,help='actual retained bounded ordinary CXC Program report')
    p.add_argument('--prepare-only',action='store_true',help='actual two compiles and link only; no target until genuine report')
    p.add_argument('--reader-only',action='store_true',help='one provider compile only for explicit missing action')
    p.add_argument('--resume-from',type=Path,help='retain exact prior compile/link actions, execute only missing target/Strict')
    p.add_argument('--receipts',type=Path,required=True)
    a=p.parse_args()
    cxc=a.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cxc_source=a.cxc_source.resolve(strict=True)
    if a.prepare_only and (a.report or a.resume_from) or not a.prepare_only and not a.report:
        p.error('prepare-only without report/resume; actual report required for target')
    if a.reader_only and not a.prepare_only:p.error('reader-only requires prepare-only')
    report=a.report.resolve(strict=True) if a.report else None
    cx=Path(__file__).resolve().parents[1];source=cx/'src/formal_report_json.cpp';header=cx/'src/formal_report_json.hpp'
    fixture=cx/'tests/fixtures/s40-native-formal-report-json/main.cpp'
    harness=(cxc_source/'dev/tests/native_formal_action_receipt.py').resolve(strict=True)
    sys.dont_write_bytecode=True;sys.path.insert(0,str(harness.parent))
    from native_formal_action_receipt import ActionLedger
    if report is not None:
        actual=read(report);need(actual['schema']=='cxc.lowir-program-facts.v1' and actual['ok'] and not actual['complete'] and
                                  len(actual['sources'])==2 and len(actual['siteObservations'])==2 and
                                  actual['normalCallerScalarControl']['observed'] and
                                  actual['normalCallerScalarControl']['hypotheses']==1024,report)
        proof=actual['formalProof']
        need(proof['schema']=='cxc.native-formal-observation.v1' and
             proof['scope']=='native.expected.normal-caller.v1' and proof['status']=='observed' and
             proof['finalAdmission'] is False and len(proof['obligations'])==10 and
             proof['obligations'][0]['state']=='observed' and proof['obligations'][-1]['state']=='pending',proof)
    ledger=ActionLedger(a.receipts,resume_from=a.resume_from)
    d=ledger.directory;prepared=a.resume_from.resolve(strict=True) if a.resume_from else d
    os.environ.clear();os.environ.update(HOME=str(d),LC_ALL='C',NO_COLOR='1',PATH='/usr/bin:/bin')
    flags=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
           '--sysroot='+str(sdk/'sysroot'),'--sdk-component=freestanding-runtime','-ffreestanding',
           '-nostdinc','-nostdinc++','-O0','-I'+str(cx/'src')]
    trace_tool=Path('/usr/bin/strace').resolve(strict=True)
    common=[cxc,sdk/'sysroot',header,harness]
    results={}
    objects=[]
    # An explicit resume may follow a previously completed reader-only
    # action or a reader+fixture+link preparation. No prior action replay.
    if a.resume_from:
        check_labels=set(ledger.previous)
        need(check_labels in ({'reader'},{'reader','fixture','link'}),check_labels)
    def action_directory(label):
        return prepared if label in ledger.previous else d
    def wrapped(label,argv,target=False,where=None):
        trace=(where or d)/(label+'.trace')
        calls='execve,execveat,connect'
        if target:calls+=',open,openat,read,close,write,mmap,munmap,mremap,brk,clone,clone3,exit,exit_group'
        return trace,[trace_tool,'--kill-on-exit','-f','-ttt','-yy','-s','4096','-e','trace='+calls,'-o',trace,*argv]

    for label,src in ([('reader',source)] if a.reader_only else [('reader',source),('fixture',fixture)]):
        action_dir=action_directory(label)
        obj=action_dir/(label+'.obj');dep=action_dir/(label+'.dependencies.json');diag=action_dir/(label+'.diagnostics.json');typed=action_dir/(label+'.typed.json')
        trace,argv=wrapped(label,[*flags,'--stats','--dependency-facts='+str(dep),'--diagnostic-facts='+str(diag),
                                  '--typed-facts='+str(typed),'-c',src,'-o',obj],where=action_dir)
        if label in ledger.previous:
            row=ledger.retain(label,argv,inputs=[*common,src],outputs=[trace,obj,dep,diag,typed],expected_rc=0)
        else:
            row=ledger.run(label,argv,inputs=[*common,src],outputs=[trace,obj,dep,diag,typed],expected_rc=0,timeout=300 if a.reader_only else 180)
        try:
            actual_exec(trace,cxc);extent=elf(obj,1)
            facts=read(dep)
            need(facts['accepted'] and facts['complete'] and facts['objectBytes']==extent,facts)
            need(read(diag)['accepted'] and read(typed)['accepted'],label)
            paths={Path(x['path']).resolve(strict=True) for x in facts['inputs']}
            need({src.resolve(),header.resolve()}<=paths and all(x.is_relative_to(sdk/'sysroot') or x in (src.resolve(),header.resolve()) for x in paths),paths)
            stats={}
            for line in (action_dir/(label+'.stderr')).read_text().splitlines():
                if line.startswith('cppgm compile stats ') and 'mir_instructions=' in line:
                    need(not stats,line);stats={k:int(v) for k,v in re.findall(r'\b(\w+)=(\d+)\b',line)}
            need(stats.get('lowir_instructions',0)>0 and stats.get('mir_instructions',0)>0 and stats.get('code_bytes',0)>0,stats)
            results[label]={'elapsedNs':row['elapsedNs'],'objectBytes':extent,'dependencyFacts':facts,'actualStats':stats}
            ledger.observe(label,'observed','actual selected Native ELF and typed/dependency/diagnostic facts')
        except Exception as exc:
            ledger.observe(label,'observer-failed',str(exc));raise
        objects.append(obj)
    if a.reader_only:
        (d/'observations.json').write_text(json.dumps(results,indent=2)+'\n')
        print('ACTUAL_NATIVE_FORMAL_REPORT_JSON_READER_PROVIDER_ONLY',flush=True)
        return
    link_dir=action_directory('link');app=link_dir/'reader.app';facts=link_dir/'link.json'
    trace,argv=wrapped('link',[*flags,*objects,'--linker=cxclinker','--link-facts',facts,'-o',app],where=link_dir)
    if 'link' in ledger.previous:
        row=ledger.retain('link',argv,inputs=[*common,*objects],outputs=[trace,app,facts],expected_rc=0)
    else:
        row=ledger.run('link',argv,inputs=[*common,*objects],outputs=[trace,app,facts],expected_rc=0,timeout=180)
    try:
        actual_exec(trace,cxc);size=elf(app,2);proof=read(facts)['proof']
        need(proof['accepted'] and proof['validatedInputs'] and proof['validatedImage'] and proof['executableBytes']==size,proof)
        results['link']={'elapsedNs':row['elapsedNs'],'actualLinkProof':proof}
        ledger.observe('link','observed','actual internal link and ELF')
    except Exception as exc:ledger.observe('link','observer-failed',str(exc));raise
    (d/'observations.json').write_text(json.dumps(results,indent=2)+'\n')
    if a.prepare_only:
        print('ACTUAL_NATIVE_FORMAL_REPORT_JSON_READER_PREPARED_ONLY',flush=True)
        return
    trace,argv=wrapped('target',[app,report],True)
    row=ledger.run('target',argv,inputs=[app,report],outputs=[trace],expected_rc=42,timeout=60)
    try:
        raw=actual_exec(trace,app);physical=target_ledger(raw,report)
        need(not (d/'target.stdout').read_bytes() and not (d/'target.stderr').read_bytes(),row)
        results['target']={'elapsedNs':row['elapsedNs'],'actualPhysical':physical,'actualReport':str(report),
                           'actualReportBytes':report.stat().st_size,'actualUnitExit':42}
        ledger.observe('target','observed','unit syntax, decoded keys, limits, collision/borrow and actual retained report checks')
    except Exception as exc:ledger.observe('target','observer-failed',str(exc));raise
    (d/'observations.json').write_text(json.dumps(results,indent=2)+'\n')
    bad=d/'strict.obj';safety=d/'strict.safety.jsonl'
    trace,argv=wrapped('strict',[*flags,'--strict','--safety-report='+str(safety),'-c',source,'-o',bad])
    row=ledger.run('strict',argv,inputs=[*common,source],outputs=[trace,safety],absent=[bad],expected_rc=1,timeout=180)
    try:
        actual_exec(trace,cxc)
        events=[json.loads(x) for x in safety.read_text().splitlines() if x]
        need(events[-1]['kind']=='summary' and not events[-1]['accepted'] and
             any(x.get('code')=='CXN0001' and x.get('unsupported') for x in events),events)
        results['strict']={'elapsedNs':row['elapsedNs'],'actualSafety':events}
        ledger.observe('strict','expected-refusal','actual unsupported Strict parser implementation; no object')
    except Exception as exc:ledger.observe('strict','observer-failed',str(exc));raise
    (d/'observations.json').write_text(json.dumps(results,indent=2)+'\n')
    print('ACTUAL_NATIVE_FORMAL_REPORT_JSON_READER_PASS',flush=True)


if __name__=='__main__':main()
