#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual own-source Native bootstrap Core/runtime closure refusal.

These probes compile unchanged production source files, not stand-ins. A
refusal establishes an unresolved boundary, never a successful bootstrap.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile
import time
import tomllib

from s01_native_first_dogfood_cli import absolute, safety_report, exec_receipts
from s15_native_sdk_trace import step


# Explicit small source frontier. A lexical include observation is not
# preprocessor reachability or proof of the complete compilation closure.
FRONTIER = (
    "src/main.cpp", "src/msvc_artifacts.cpp", "src/msvc_artifacts.hpp",
    "src/msvc_backend.hpp", "src/cx.hpp", "src/filesystem.hpp",
    "src/runtime/cxrt.cpp", "src/runtime/cxrt.hpp", "src/runtime/cxabi.cpp",
    "support/cx/core/result.hpp", "support/cx/core/bounded.hpp",
    "third_party/include/nlohmann/json.hpp",
)
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
PROBES = (
    ("cx-first", "cx", "src/msvc_artifacts.cpp", ("algorithm",)),
    ("cxrt", "cxrt", "src/runtime/cxrt.cpp", ("array",)),
)


def actual_manifest(source, name):
    path = source/"packages"/name/"cx.toml"
    data = tomllib.loads(path.read_text())
    declared = data["native"]["sources"]
    assert len(set(declared)) == len(declared)
    assert all((source/item).is_file() for item in declared)
    return data, {"manifest":str(path),"sourceDeclarations":len(declared),
                  "languageEdition":data["package"]["cpp"],
                  "toolchain":data["toolchain"],"requires":data.get("requires",{}),
                  "modules":data["native"].get("modules",False),
                  "dependencies":data.get("dependencies",{}),
                  "link":data["native"].get("link",[]),
                  "linuxLink":data["native"].get("target",{}).get("linux-x64",{}).get("link",[])}


def frontier(source, sdk):
    include_root = sdk/"sysroot/usr/include"
    installed = sorted(path.name for path in include_root.iterdir() if path.is_file())
    rows, bytes_read, includes = [], 0, 0
    for name in FRONTIER:
        path = source/name
        raw = path.read_bytes()
        # This bounded observation reads real source, no generated mock headers.
        assert len(raw) <= 2*1024*1024, name
        text = raw.decode("utf-8")
        bytes_read += len(raw)
        items = []
        for m in INCLUDE.finditer(text):
            kind, header = m.groups()
            includes += 1
            if kind == "<":
                record = {"header":header,"line":text.count("\n",0,m.start())+1,
                          "baseSdkPresent":(include_root/header).is_file(),
                          "repositoryVendorPresent":(source/"third_party/include"/header).is_file(),
                          "repositorySupportPresent":(source/"support"/header).is_file()}
                items.append(record)
        rows.append({"file":name,"bytes":len(raw),"literalAngleIncludes":items})
    return {"interpretation":"lexical literal include observations only; no preprocessor closure claim",
            "baseSdkHeaders":installed,"files":rows,"work":{"filesRead":len(rows),
                "sourceBytesRead":bytes_read,"literalIncludeOccurrences":includes}}


def observed_missing_header(report, source, expected_headers):
    assert report["accepted"] is False and report["diagnosticCount"]>0,report
    matches=[]
    for row in report["diagnostics"]:
        loc=row.get("location")
        if row.get("stage")!="preprocess" or row.get("message")!="include file not found" or not loc:
            continue
        physical=absolute(loc["file"],source)
        assert physical.is_relative_to(source) and physical.is_file(),loc
        written=physical.read_text().splitlines()[loc["line"]-1]
        hit=INCLUDE.match(written)
        if hit and hit.group(2) in expected_headers:
            matches.append({"location":loc,"writtenHeader":hit.group(2),"message":row["message"]})
    assert matches,report
    return matches


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",required=True,type=Path)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    p.add_argument("--resume-first",type=Path,help="reuse exact prior first-probe raw receipts; no repeat compile")
    a=p.parse_args()
    source=Path(__file__).resolve().parents[1]; driver=a.cxc.resolve(); sdk=driver.parent.parent
    receipts=a.receipts.resolve(); receipts.mkdir(parents=True,exist_ok=True)
    if a.work:a.work.mkdir(parents=True,exist_ok=True)
    env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"}
    start=time.monotonic()
    manifests={}; metadata={}
    for name in ("cx","cxrt","cxabi"):
        manifests[name],metadata[name]=actual_manifest(source,name)
    assert metadata["cx"]["sourceDeclarations"]>1
    assert manifests["cx"]["native"]["sources"][0]==PROBES[0][2]
    assert manifests["cxrt"]["native"]["sources"]==[PROBES[-1][2]]
    assert manifests["cxabi"]["dependencies"].get("cxrt")=="workspace"
    header_frontier=frontier(source,sdk)
    (receipts/"source-frontier.json").write_text(json.dumps({"manifests":metadata,"frontier":header_frontier},indent=2))
    observations=[]
    probes=PROBES
    if a.resume_first:
        saved=a.resume_first.resolve()
        prior=json.loads((saved/"partial-observation.json").read_text())
        assert len(prior)==1
        detail=prior[0]; label,package,relative,headers=PROBES[0]
        assert detail["label"]==label and detail["package"]==package and detail["source"]==str(source/relative)
        assert detail["rc"]==int((saved/(label+".exit")).read_text())!=0
        assert detail["stdout"]==(saved/(label+".stdout")).read_text() and detail["stderr"]==(saved/(label+".stderr")).read_text()
        assert detail["newObjectAbsent"] and detail["typedSuccessAbsent"] and not detail["linkInvoked"] and not detail["targetInvoked"]
        rows=exec_receipts((saved/(label+".exec")).read_text())
        assert len(rows)==1 and absolute(rows[0]["exe"],source)==driver
        args=rows[0]["argv"]; assert "-c" in args and args[args.index("-c")+1]==str(source/relative)
        assert "--strict" in args and "--backend=native" in args and "--linker=cxclinker" not in args
        report=json.loads((saved/(label+".diagnostic.json")).read_text())
        detail["actualMissingHeader"]=observed_missing_header(report,source,headers)
        for suffix in (".exec",".exit",".stdout",".stderr",".diagnostic.json"):
            pth=saved/(label+suffix)
            if pth.parent!=receipts:shutil.copyfile(pth,receipts/pth.name)
        detail["resumedFirstReceipt"]=True
        observations.append(detail)
        probes=PROBES[1:]
    with tempfile.TemporaryDirectory(prefix="s40-native-closure-",dir=a.work) as tmp:
        work=Path(tmp).resolve()
        for label,package,relative,expected_headers in probes:
            manifest=manifests[package]
            src=source/relative
            assert relative in manifest["native"]["sources"]
            obj=work/(label+".o")
            safety=work/(label+".safety.jsonl")
            typed=work/(label+".typed.json")
            diagnostic=work/(label+".diagnostic.json")
            # Direct, scoped probe of actual production TU. Includes from
            # authored manifest plus actual CMake-declared vendored include
            # path. No host headers, libraries, alternate compiler or link.
            common=manifest["native"].get("common",{})
            includes=[source/x for x in common.get("includes",[])]
            if package=="cx":includes.append(source/"third_party/include")
            argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
                  f"--sysroot={sdk/'sysroot'}",f"-std=c++{manifest['package']['cpp']}",
                  "--strict","-O0","-nostdinc","-nostdinc++",f"--safety-report={safety}",
                  f"--typed-facts={typed}",f"--diagnostic-facts={diagnostic}"]
            for path in includes:argv += ["-I",path]
            for definition in common.get("defines",[]):argv += ["-D",definition]
            argv += ["-c",src,"-o",obj]
            before=time.monotonic()
            result,rows=step(label,a.strace,argv,work,env,receipts)
            assert len(rows)==1 and absolute(rows[0]["exe"],work)==driver and "-c" in rows[0]["argv"],rows
            assert "--strict" in rows[0]["argv"] and "--linker=cxclinker" not in rows[0]["argv"]
            for pth in (safety,typed,diagnostic):
                if pth.is_file():shutil.copyfile(pth,receipts/pth.name)
            detail={"label":label,"package":package,"source":str(src),"rc":result.returncode,
                    "elapsedSeconds":time.monotonic()-before,"stdout":result.stdout,"stderr":result.stderr,
                    "newObjectAbsent":not obj.exists(),"typedSuccessAbsent":not typed.exists(),
                    "linkInvoked":False,"targetInvoked":False}
            observations.append(detail)
            (receipts/"partial-observation.json").write_text(json.dumps(observations,indent=2))
            # Current stage owns fail-closed evidence of the unresolved real
            # frontier, not success disguised as a missing-header test.
            assert result.returncode!=0 and not obj.exists() and not typed.exists(),detail
            if safety.is_file():
                _,summary,_=safety_report(safety)
                assert summary["accepted"] is False,summary
            assert diagnostic.is_file(),detail
            report=json.loads(diagnostic.read_text())
            detail["actualMissingHeader"]=observed_missing_header(report,source,expected_headers)
        out={"scope":"scoped-current-production-tu-blockers","nativeStrictSelfBootstrapAccepted":False,
             "wholeProductionBootstrapAttempt":"separate-gate-required",
             "manifests":metadata,"frontier":header_frontier,"probes":observations,
             "observedWork":{"compile":len(observations),"link":0,"target":0},
             "elapsedSeconds":time.monotonic()-start,"resumedFirstReceipt":bool(a.resume_first)}
        (receipts/"observation.json").write_text(json.dumps(out,indent=2))
        print(json.dumps(out))


if __name__=="__main__":
    main()
