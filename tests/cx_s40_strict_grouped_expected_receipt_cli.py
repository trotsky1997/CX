#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual new scoped expected receipt and historical relation controls (no CXC replay)."""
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
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ("cx","accepted","pending","scalar","directory"):
        ap.add_argument("--"+name,type=Path,required=True)
    a=ap.parse_args()
    cx,new,pending,scalar=(p.resolve(strict=True) for p in (a.cx,a.accepted,a.pending,a.scalar))
    originals={p:p.read_bytes() for p in (new,pending,scalar)}
    actual,old,legacy=(json.loads(originals[p]) for p in (new,pending,scalar))
    assert actual["schema"]=="cx.strict.group-task.v1" and actual["status"]=="verified-scoped"
    assert actual["exitCode"]==actual["compilerExit"]==0 and actual["scopedStrictAccepted"] is True
    assert actual["groupScope"]=="grouped-expected-closed-program-v1"
    assert actual["exceptionProfile"]=="no-language-eh" and actual["argv"].count("-fno-exceptions")==1
    assert not actual["fullStrict"] and not actual["finalAdmission"]
    summary=actual["safety"]["summary"];own=actual["ownership"]
    assert summary["groupedExpectedFinalAdmission"] is True and summary["groupedExpectedFinalAdmissionScope"]==actual["groupScope"]
    assert summary["accepted"] and summary["errors"]==summary["unsafe"]==0 and not actual["diagnostics"]
    assert len(actual["safety"]["discharged"])==7 and own["objectBytes"]==summary["objectBytes"]>0
    assert own["schema"]=="cxc.native-grouped-expected-ownership.v1" and own["scope"]==actual["groupScope"]
    assert len(own["functions"])==5 and len(own["edges"])==8 and len(own["owners"])==4 and len(own["reads"])==6
    assert old["status"]=="pending" and not old["scopedStrictAccepted"] and "ownership" not in old
    assert legacy["status"]=="verified-scoped" and legacy["ownership"]["schema"]=="cxc.native-ownership-facts.v1"
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    tracer=Path(shutil.which("strace")).resolve(strict=True);runs=[]
    def run(label,operation,paths,code):
        argv=[cx,"strict",operation,*paths,"--json"];trace=out/(label+".trace")
        start=time.monotonic_ns()
        q=subprocess.run([tracer,"--kill-on-exit","-f","-ttt","-yy","-v","-s","8192",
                          "-e","trace="+READ_ONLY_TRACE,"-o",trace,*argv],cwd=out,
                         env={"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=180)
        (out/(label+".stdout")).write_bytes(q.stdout);(out/(label+".stderr")).write_bytes(q.stderr)
        runs.append({"label":label,"rc":q.returncode,"elapsedNs":time.monotonic_ns()-start,"argv":list(map(str,argv))})
        (out/"observation.json").write_text(json.dumps({"status":"observed","runs":runs},indent=2)+"\n")
        assert q.returncode==code and not q.stderr
        read_only_trace(trace,cx,argv,paths)
        j=json.loads(q.stdout)
        assert j["historical"] and not j["currentProof"] and not j["fullStrict"] and not j["finalAdmission"]
        assert j["compilerActions"]==j["discoveryActions"]==j["targetActions"]==0
        return j
    moved=out/"actual-historical-copy.json";moved.write_bytes(originals[new])
    r=run("actual-accepted","inspect",[moved],3)["receipt"]
    assert r["scopedStrictAcceptedHistorical"] and r["groupScope"]==actual["groupScope"]
    assert r["scope"]==actual["groupScope"] and r["ownership"]==own and r["safety"]==actual["safety"]
    r=run("actual-pending","inspect",[pending],3)["receipt"]
    assert not r["scopedStrictAcceptedHistorical"] and r["groupScope"]=="native-interprocedural-ownership-v1"
    r=run("actual-scalar","inspect",[scalar],3)["receipt"]
    assert r["scopedStrictAcceptedHistorical"] and r["ownership"]==legacy["ownership"]
    assert run("actual-self","compare",[moved,moved],3)["comparable"]
    assert not run("actual-pending-different","compare",[pending,moved],2)["comparable"]
    # Only malformed copies; never construct a synthetic admitted receipt.
    def replace(path,value):
        def mutate(x):
            for key in path[:-1]:x=x[key]
            x[path[-1]]=value
        return mutate
    cases=[
        ("legacy-scope",("groupScope",),"native-interprocedural-ownership-v1"),
        ("wrong-profile",("exceptionProfile",),"default"),
        ("missing-authority-marker",("safety","summary","groupedExpectedFinalAdmission"),False),
        ("wrong-discharged-count",("safety","summary","groupedExpectedDischargedSourceRows"),6),
        ("wrong-discharged-source",("safety","discharged",0,"file"),"/other.cpp"),
        ("fake-scalar-count",("safety","summary","functions"),5),
        ("wrong-ownership-schema",("ownership","schema"),"cxc.native-ownership-facts.v1"),
        ("wrong-object-extent",("ownership","objectBytes"),own["objectBytes"]+1),
        ("duplicate-definition",("ownership","functions",1,"symbolId"),own["functions"][0]["symbolId"]),
        ("wrong-signature",("ownership","edges",0,"signatureId"),0xffffffff),
        ("wrong-edge-slot",("ownership","edges",0,"slotId"),0xffffffff),
        ("duplicate-owner-slot",("ownership","owners",1,"slotId"),own["owners"][0]["slotId"]),
        ("duplicate-read",("ownership","reads",1,"instructionId"),own["reads"][0]["instructionId"]),
        ("wrong-guard-bit",("ownership","reads",0,"guardBit"),2),
        ("wrong-field-width",("ownership","reads",0,"width"),2),
        ("wrong-layout-alignment",("ownership","layout","alignment"),8),
        ("wrong-work-count",("ownership","work","crossUnitEdges"),8),
    ]
    for label,path,value in cases:
        x=copy.deepcopy(actual);replace(path,value)(x)
        p=out/(label+".json");p.write_text(json.dumps(x))
        j=run(label,"inspect",[p],2)
        assert j["status"]=="invalid" and "receipt" not in j
    assert moved.read_bytes()==originals[new] and all(p.read_bytes()==b for p,b in originals.items())
    (out/"observation.json").write_text(json.dumps({"status":"accepted","runs":runs,
        "compilerActions":0,"discoveryActions":0,"targetActions":0,"malformedCopies":len(cases),
        "actualAccepted":str(new),"actualPending":str(pending),"actualScalar":str(scalar)},indent=2)+"\n")


if __name__=="__main__":
    main()
