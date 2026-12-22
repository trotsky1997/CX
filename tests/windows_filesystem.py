#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Safe fixed-only fs shim contracts from the exact frozen production namespace.

The platform implementation shares a TU with unrelated process/SDK code. Extract
its complete namespace, unmodified, into a small test TU instead of supplying
mocks or weakening the linker. CX builds the two-TU C++29 test and embeds the
same longPathAware manifest through its normal native resource producer.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--schema", action="store_true")
    args = parser.parse_args()
    if os.name != "nt":
        raise SystemExit("native Windows is required")
    root = Path(__file__).resolve().parents[1]
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    inputs = ["src/windows.cpp", "src/filesystem.hpp", "src/windows.manifest", "tests/windows_filesystem.cpp"]
    before = {n:digest(root/n) for n in inputs}
    pins = {str(p):digest(p) for p in [cx,cxc,cxc.parents[1]/"share/cxc/sdk.json"]}
    raw = (root/"src/windows.cpp").read_bytes()
    begin = raw.index(b"namespace cx::fs {")
    end = raw.index(b"namespace cx {",begin)
    body = raw[begin:end]
    if b"if (p.empty())" not in body or b"if (root.empty())" not in body:
        raise RuntimeError("this contract is for the corrected implementation only")
    arena = Path(tempfile.mkdtemp(prefix="cx_fs_contract_"))
    project = arena/"project"; project.mkdir()
    shutil.copyfile(root/"tests/windows_filesystem.cpp",project/"main.cpp")
    shutil.copyfile(root/"src/filesystem.hpp",project/"filesystem.hpp")
    shutil.copyfile(root/"src/windows.manifest",project/"windows.manifest")
    preamble = (b'#include "filesystem.hpp"\n#include <windows.h>\n#include <string>\n'
                b'#include <string_view>\n#include <utility>\n#include <vector>\n'
                b'namespace cx { using Path = std::filesystem::path; }\n')
    (project/"filesystem_impl.cpp").write_bytes(preamble+body)
    (project/"cx.toml").write_text('''[package]
name="filesystem-contract"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[requires]
reflection=true
contracts=true
proposals=["P2688R7","P2841R7","P2996R13","P3097R3"]
[safety]
mode="legacy"
[native]
kind="app"
modules=true
sources=["main.cpp","filesystem_impl.cpp"]
link=["-static"]
[native.common]
defines=["NOMINMAX","WIN32_LEAN_AND_MEAN","_WIN32_WINNT=0x0A00","WINVER=0x0A00"]
[native.target.windows-x64-gnu]
manifest="windows.manifest"
[native.release]
flags=["-Os","-g0"]
''',encoding="utf-8")
    fixture = arena/"fixture"
    deep = fixture/("p"*110)/("q"*100)
    (deep/"nested").mkdir(parents=True)
    for name,value in [("one.txt","one"),("two.txt","two"),("nested/child.txt","child")]:
        (deep/name).write_text(value+"\n",encoding="utf-8")
    (fixture/"keep.txt").write_text("keep\n",encoding="utf-8")
    temporary = arena/"tmp";temporary.mkdir()
    env={k:os.environ[k] for k in ["SystemRoot","WINDIR"] if k in os.environ}
    env.update(PATH=str(Path(os.environ["SystemRoot"])/"System32"),CX_CXC=str(cxc),
               TEMP=str(temporary),TMP=str(temporary),TMPDIR=str(temporary),
               CX_SDK_STORE=str(arena/"sdks"),CX_TARGET_STORE=str(arena/"targets"),
               SOURCE_DATE_EPOCH="1797120000",TZ="UTC",LANG="C",LC_ALL="C",NO_COLOR="1")
    command=[str(cx),"build","--workspace","--release","--offline","--rebuild","--compiler","cxc","--json","-j1"]
    built=subprocess.run(command,cwd=project,env=env,capture_output=True,text=True,encoding="utf-8",timeout=300)
    report={"format":"cx.windows-filesystem-contract/1","ok":False,"arena":str(arena),"sourceBefore":before,"producerBefore":pins,
            "implementation":{"method":"exact production namespace bytes with standard includes and identical Path alias","namespaceBytesSha256":hashlib.sha256(body).hexdigest(),"path":str(project/"filesystem_impl.cpp"),"sha256":digest(project/"filesystem_impl.cpp")},
            "build":{"argv":command,"cwd":str(project),"exitCode":built.returncode,"stdout":built.stdout,"stderr":built.stderr},
            "deepFileChars":len(str(deep/"one.txt")),"oldEmptyDeletionNeverExecuted":True,"directlyLinksProductionObject":False}
    try:
        if built.returncode:
            raise RuntimeError(built.stderr[-3000:])
        response=json.loads(built.stdout);report["build"]["response"]=response
        if args.schema:
            from jsonschema import Draft202012Validator
            Draft202012Validator(json.loads((root/"schema/automation.schema.json").read_bytes())).validate(response)
            report["build"]["schemaValidated"]=True
        flags=["-std=c++29","-fmodules","-freflection","-fcontracts","-fcontract-evaluation-semantic=enforce","-fpattern-matching"]
        assert response["compiled"]==2 and response["cached"]==0 and all(all(f in u["arguments"] for f in flags) for u in response["units"])
        output=Path(response["outputs"]["filesystem-contract"])
        argv=[str(output),str(fixture),str(deep)]
        run=subprocess.run(argv,cwd=fixture,env=env,capture_output=True,text=True,encoding="utf-8",timeout=60)
        report["run"]={"argv":argv,"cwd":str(fixture),"exitCode":run.returncode,"stdout":run.stdout,"stderr":run.stderr,"programSha256":digest(output)}
        report["sourceAfter"]={n:digest(root/n) for n in inputs}
        report["producerAfter"]={p:digest(Path(p)) for p in pins}
        report["ok"]=run.returncode==0 and before==report["sourceAfter"] and pins==report["producerAfter"] and (fixture/"keep.txt").read_text()=="keep\n"
    finally:
        args.out.parent.mkdir(parents=True,exist_ok=True)
        args.out.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({"ok":report["ok"],"compiled":response["compiled"],"cached":response["cached"],"runExit":report["run"]["exitCode"],"deepFileChars":report["deepFileChars"]}))
    raise SystemExit(0 if report["ok"] else 1)


if __name__=="__main__":
    main()
