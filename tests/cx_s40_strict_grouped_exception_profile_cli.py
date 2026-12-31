#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check exact recorded no-language-EH profile against a real future grouped task."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from cx_s40_strict_native_v2_integration_cli import READ_ONLY_TRACE, read_only_trace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "profiled", "default", "directory"):
        parser.add_argument("--" + name,type=Path,required=True)
    a = parser.parse_args()
    cx, profiled, default = (p.resolve(strict=True) for p in (a.cx,a.profiled,a.default))
    originals = {p:p.read_bytes() for p in (profiled,default)}
    selected,old = (json.loads(originals[p]) for p in (profiled,default))
    assert selected["schema"] == old["schema"] == "cx.strict.group-task.v1"
    assert selected["operation"] == old["operation"] == "check"
    assert selected["status"] in ("pending","refused","verified-scoped")
    assert selected["exceptionProfile"] == "no-language-eh"
    assert "exceptionProfile" not in old and "-fno-exceptions" not in old["argv"]
    args=selected["argv"]
    assert args==selected["compilerAction"]["argv"] and args.count("-fno-exceptions")==1
    assert args[args.index("-ffreestanding")+1:args.index("-ffreestanding")+3]==["-fno-exceptions","-nostdinc"]
    out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    tracer=Path(shutil.which("strace")).resolve(strict=True)
    runs=[]
    def run(label,operation,paths,code):
        argv=[cx,"strict",operation,*paths,"--json"]
        trace=out/(label+".trace")
        start=time.monotonic_ns()
        q=subprocess.run([tracer,"--kill-on-exit","-f","-ttt","-yy","-v","-s","8192",
                          "-e","trace="+READ_ONLY_TRACE,"-o",trace,*argv],cwd=out,
                         env={"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=180)
        (out/(label+".stdout")).write_bytes(q.stdout)
        (out/(label+".stderr")).write_bytes(q.stderr)
        runs.append({"label":label,"argv":list(map(str,argv)),"rc":q.returncode,"elapsedNs":time.monotonic_ns()-start})
        (out/"observation.json").write_text(json.dumps({"status":"observed","runs":runs},indent=2)+"\n")
        assert q.returncode==code and not q.stderr
        read_only_trace(trace,cx,argv,paths)
        j=json.loads(q.stdout)
        assert j["historical"] and not j["currentProof"] and not j["fullStrict"] and not j["finalAdmission"]
        assert j["compilerActions"]==j["discoveryActions"]==j["targetActions"]==0
        return j
    assert run("actual-profiled","inspect",[profiled],3)["receipt"]["exceptionProfile"]=="no-language-eh"
    assert "exceptionProfile" not in run("actual-default","inspect",[default],3)["receipt"]
    comparison=run("actual-context-different","compare",[default,profiled],2)
    assert not comparison["comparable"]
    if (selected["compiler"],selected["sdkRoot"],selected["sysroot"]) == (old["compiler"],old["sdkRoot"],old["sysroot"]):
        if (selected["sources"]==old["sources"] and next(x for x in args if x.startswith("-std=c++"))==
            next(x for x in old["argv"] if x.startswith("-std=c++"))):
            assert comparison["comparisonReason"]=="recorded compiler flags differ"
    assert run("actual-self","compare",[profiled,profiled],3)["comparable"]
    def modify_argv(value, action):
        argv=list(value["argv"])
        action(argv)
        value["argv"]=argv
        value["compilerAction"]["argv"]=list(argv)
    # Copies with contradictory metadata or action syntax are deliberately malformed.
    def missing(x): del x["exceptionProfile"]
    def wrong(x): x["exceptionProfile"]="unknown"
    def remove_flag(x): modify_argv(x,lambda y:y.remove("-fno-exceptions"))
    def duplicate_flag(x): modify_argv(x,lambda y:y.insert(y.index("-fno-exceptions"),"-fno-exceptions"))
    def misplaced_flag(x):
        def move(y):
            y.remove("-fno-exceptions")
            y.insert(y.index("-nostdinc++"),"-fno-exceptions")
        modify_argv(x,move)
    cases=[("missing-profile",selected,missing),("unknown-profile",selected,wrong),
           ("missing-flag",selected,remove_flag),("duplicate-flag",selected,duplicate_flag),
           ("misplaced-flag",selected,misplaced_flag),
           ("field-without-flag",old,lambda x:x.update(exceptionProfile="no-language-eh"))]
    for label,origin,mutate in cases:
        x=copy.deepcopy(origin)
        mutate(x)
        path=out/(label+".json")
        path.write_text(json.dumps(x))
        j=run(label,"inspect",[path],2)
        assert j["status"]=="invalid" and "receipt" not in j
    assert all(p.read_bytes()==b for p,b in originals.items())
    (out/"observation.json").write_text(json.dumps({
        "status":"accepted","runs":runs,"compilerActions":0,"discoveryActions":0,"targetActions":0,
        "actualProfiled":str(profiled),"actualDefault":str(default),"malformedCopies":len(cases)
    },indent=2)+"\n")


if __name__=="__main__":
    main()
