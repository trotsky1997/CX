#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build real S02 Buffer positives with public Strict, reject only exact caller diagnostics."""
import argparse
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler",type=Path,required=True)
    parser.add_argument("--executor",type=Path,required=True)
    parser.add_argument("--include",type=Path,required=True)
    parser.add_argument("--case",action="append",help="Run only named changed case(s)")
    args=parser.parse_args()
    tests=Path(__file__).resolve().parent
    fixture=tests/"fixtures/s02-buffer-strict"
    cases={
        tests/"core_allocator_strict.cpp":None,
        fixture/"owned.cpp":None,
        tests/"core_allocator_raw_deref_negative.cpp":"CX1003",
        fixture/"escaped-view.cpp":"CX2004",
        fixture/"escaped-slice.cpp":"CX2004",
        fixture/"escaped-resource.cpp":"CX2004",
        fixture/"escaped-resource-factory.cpp":"CX2004",
        fixture/"unchecked.cpp":"CX2005",
        fixture/"invalidated.cpp":"CX2003|CX2008",
        fixture/"temporary.cpp":"deleted",
        fixture/"consumed.cpp":"CX2002",
    }
    sites={
        "core_allocator_raw_deref_negative.cpp":(6,),
        "escaped-view.cpp":(5,), "escaped-slice.cpp":(5,),
        "escaped-resource.cpp":(6,), "escaped-resource-factory.cpp":(6,),
        "unchecked.cpp":(4,), "invalidated.cpp":(6,7), "temporary.cpp":(4,),
        "consumed.cpp":(7,),
    }
    if args.case:
        selected={source:expected for source,expected in cases.items() if source.name in args.case}
        if len(selected)!=len(set(args.case)):
            parser.error("Unknown requested case")
        cases=selected
    failures=0
    with TemporaryDirectory(prefix="s02-buffer-strict-") as tmp:
        root=Path(tmp)
        for i,(source,expected) in enumerate(cases.items()):
            exe=root/f"run-{i}"
            report=root/f"report-{i}.jsonl"
            command=[str(args.compiler.resolve()),"--backend=gcc","-std=c++29","--strict",
                     "-I"+str(args.include.resolve()),"--safety-report="+str(report),str(source)]
            command+=["-o",str(exe)] if expected is None else ["-fsyntax-only"]
            compile_run=subprocess.run(command,cwd=root,text=True,capture_output=True,timeout=120)
            events=[json.loads(s) for s in report.read_text().splitlines()] if report.is_file() else []
            summary=events[-1] if events else {}
            policy=bool(events and events[0].get("kind")=="policy" and events[0].get("mode")==1
                        and summary.get("kind")=="summary")
            primary="\n".join(line for line in compile_run.stderr.splitlines()
                              if any(line.startswith(str(source)+f":{n}:") for n in sites.get(source.name,()))
                              and "error:" in line)
            runtime=None
            if expected is None:
                ok=(compile_run.returncode==0 and exe.is_file() and policy and summary.get("errors")==0
                    and summary.get("unsafe")==0 and summary.get("functions",0)>0)
                if ok:
                    runtime=subprocess.run([str(args.executor.resolve()),str(exe)],cwd=root,
                                           text=True,capture_output=True,timeout=45).returncode
                    ok=runtime==0
            elif expected=="deleted":
                # Standard deleted member rejection can precede Strict report.
                ok=compile_run.returncode not in (0,70) and "deleted" in primary
            else:
                ok=compile_run.returncode not in (0,70) and policy and re.search(expected,primary) is not None
            print(json.dumps({"source":source.name,"expected":expected,"rc":compile_run.returncode,
                              "runtime":runtime,"summary":summary,"primary":primary,
                              "diagnostics":[e for e in events if e.get("kind")=="diagnostic"],
                              "passed":ok,"stderr":compile_run.stderr}),flush=True)
            failures+=not ok
    print(f"S02 Buffer Strict actual: cases={len(cases)} matched={len(cases)-failures} mismatches={failures}")
    return int(failures!=0)

if __name__=="__main__":
    raise SystemExit(main())
