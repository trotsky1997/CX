#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Concrete S02 public container Strict contract; only the legitimate program runs."""
import argparse
import json
import re
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--compiler',type=Path,required=True)
    p.add_argument('--executor',type=Path,required=True)
    p.add_argument('--include',type=Path,required=True)
    p.add_argument('--fixtures',type=Path,default=Path(__file__).resolve().parent/'fixtures/s02-container-strict')
    p.add_argument('--case',action='append',help='Run only changed named fixture(s)')
    args=p.parse_args()
    cases={'positive.cpp':(None,None),'escape_stack.cpp':('CX2004',7),
           'escape_matrix.cpp':('CX2004',9),'unchecked_index.cpp':('CX2005',5),
           'stale_ring.cpp':('CX2008',9),'temporary_stack.cpp':('deleted',4)}
    if args.case:
        assert all(c in cases for c in args.case),args.case
        cases={c:cases[c] for c in args.case}
    mismatches=0
    with TemporaryDirectory(prefix='s02-container-strict-') as tmp:
        root=Path(tmp)
        for filename,(expected,line) in cases.items():
            report=root/(filename+'.jsonl');exe=root/'positive'
            source=args.fixtures.resolve()/filename
            cmd=[str(args.compiler.resolve()),'--backend=gcc','--experimental','-std=c++29','--strict',
                 '-I'+str(args.include.resolve()),'--safety-report='+str(report),str(source)]
            cmd+=['-o',str(exe)] if expected is None else ['-fsyntax-only']
            result=subprocess.run(cmd,cwd=root,text=True,capture_output=True,timeout=120)
            events=[json.loads(line) for line in report.read_text().splitlines()] if report.is_file() else []
            primary=' '.join(line for line in result.stderr.splitlines()
                             if line.startswith(str(source)+':') and 'error:' in line)
            source_codes=sorted(set(re.findall('CX[0-9]{4}',primary)))
            exact=' '.join(note for note in result.stderr.splitlines()
                           if line is not None and note.startswith(str(source)+':'+str(line)+':')
                           and 'error:' in note)
            exact_codes=sorted(set(re.findall('CX[0-9]{4}',exact)))
            diagnostics=[e for e in events if e.get('kind')=='diagnostic']
            summary=events[-1] if events else {}
            policy=bool(events and events[0].get('kind')=='policy' and events[0].get('mode')==1 and summary.get('kind')=='summary')
            status=None
            if expected is None:
                ok=(result.returncode==0 and exe.is_file() and policy and summary.get('errors')==0 and summary.get('unsafe')==0)
                if ok:
                    status=subprocess.run([str(args.executor.resolve()),str(exe)],cwd=root,timeout=45).returncode
                    ok=status==0
            elif expected=='deleted':
                # The language deleted-member failure is not a checker claim.
                ok=(result.returncode not in (0,70) and 'deleted' in exact)
            else:
                ok=(result.returncode not in (0,70) and policy and expected in exact_codes)
            print(json.dumps({'source':filename,'expected':expected,'exit':result.returncode,'sourceCodes':source_codes,'expectedLine':line,'exactCodes':exact_codes,
                              'summary':summary,'diagnostics':diagnostics,'runtime':status,
                              'passed':ok,'stderr':result.stderr}),flush=True)
            if not ok:mismatches+=1
    print(f'S02 container Strict: cases={len(cases)} passed={len(cases)-mismatches} mismatches={mismatches}')
    return int(mismatches!=0)
if __name__=='__main__':raise SystemExit(main())
