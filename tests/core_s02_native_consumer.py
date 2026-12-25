#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native-only Core program and compile-only Strict escape gate."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler",type=Path,required=True)
    parser.add_argument("--include",type=Path,required=True)
    parser.add_argument("--system-include",type=Path,action="append",default=[])
    args=parser.parse_args()
    fixtures=Path(__file__).resolve().parent/"fixtures/s02-native-core"
    compiler=str(args.compiler.resolve())
    version=subprocess.run([compiler,"--backend=native","--version","--json"],
                           text=True,capture_output=True,timeout=30)
    identity=json.loads(version.stdout)
    if version.returncode or identity.get("backend")!="native" or identity.get("gnuDriver") is not None:
        print(json.dumps({"passed":False,"version":identity}))
        return 1
    args_base=[compiler,"--backend=native","-std=c++29","-I"+str(args.include.resolve())]
    args_base += ["-I"+str(p.resolve()) for p in args.system_include]
    cases=("ordinary","strict-positive","strict-escape")
    passed=0
    with tempfile.TemporaryDirectory(prefix="cx-s02-native-") as temp:
        root=Path(temp)
        for case in cases:
            negative=case=="strict-escape"
            strict=case!="ordinary"
            src=fixtures/("escape.cpp" if negative else "positive.cpp")
            out=root/case
            report=root/(case+".jsonl")
            command=args_base[:]
            if strict: command+=["--strict","--safety-report="+str(report)]
            command+=[str(src)]
            command+=["-fsyntax-only"] if negative else ["-o",str(out)]
            r=subprocess.run(command,cwd=root,text=True,capture_output=True,timeout=120)
            events=[json.loads(line) for line in report.read_text().splitlines()] if report.is_file() else []
            summary=events[-1] if events else {}
            correct_policy=bool(events and events[0].get("kind")=="policy"
                                and events[0].get("mode")==1 and summary.get("kind")=="summary")
            runtime=None
            if negative:
                expected=any(line.startswith(str(src)+":6:") and "CX2004" in line
                             and "error:" in line for line in r.stderr.splitlines())
                ok=r.returncode not in (0,2,70) and correct_policy and expected
            else:
                ok=r.returncode==0 and out.is_file()
                if strict:
                    ok=ok and correct_policy and summary.get("unsafe")==0 and summary.get("errors")==0
                if ok:
                    runtime=subprocess.run([str(out)],cwd=root,text=True,capture_output=True,timeout=30).returncode
                    ok=runtime==0
            passed+=int(ok)
            print(json.dumps({"mode":case,"rc":r.returncode,"runtime":runtime,
                              "summary":summary,"passed":ok,"stderr":r.stderr}),flush=True)
    print(f"Native-only public Core: {passed}/{len(cases)}")
    return int(passed!=len(cases))
if __name__=="__main__":
    raise SystemExit(main())
