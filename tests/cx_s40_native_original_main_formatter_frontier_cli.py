#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Single actual original CX entry diagnostic gate after the CP146 formatter frontier."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import time


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--formatter-header-bytes",type=int,required=True)
    ap.add_argument("--receipts",type=Path,required=True)
    a=ap.parse_args()
    root=Path(__file__).resolve().parents[1]
    stage=root.parent
    assert root.name=="source",root
    prior_path=stage/"work/cp146-native-catalog-counted-copy-original/receipts/observation.json"
    prior=json.loads(prior_path.read_bytes())
    source=root/"src/main.cpp";formatter=root/"src/cxfmt_range_options.hpp"
    assert source.stat().st_size==prior["sourceBytes"]==108715
    assert formatter.stat().st_size==a.formatter_header_bytes>0
    assert prior["source"]==str(source) and prior["exitCode"]==1
    diagnostic=prior["diagnostics"]
    assert diagnostic["complete"] and diagnostic["diagnosticCount"]==1 and diagnostic["omittedDiagnostics"]==0
    first=diagnostic["diagnostics"][0]
    assert first["message"]=="undeclared name" and first["stage"]=="semantic"
    assert first["location"]["file"]==str(formatter) and first["location"]["line"]==20 and first["location"]["column"]==42
    assert first["range"]["end"]["column"]==44
    sdk=stage/"installed-g1-cp144-grouped-final-admission-runtime";cxc=sdk/"bin/cxc"
    assert cxc.is_file()
    old=prior_path.parent
    # No imported arbitrary argv execution: validate the entire previous
    # actual action against the one selected original scope.
    expected=[str(cxc),"--backend=native","--compile-device=cpu","--target=linux","-std=c++29","--strict",
        "-nostdinc","-nostdinc++","--sysroot="+str(sdk/"sysroot"),"-O0","-fdiagnostics-color=never",
        "-ffreestanding","--sdk-component=freestanding-runtime","-I",str(root/"src"),"-I",str(root/"support"),
        "-I",str(root/"examples/core-next/compat"),"-I",str(root/"third_party/include"),"-DCX_HAS_IPC=1",
        "-DCX_WITH_TENSOR=1","-DCX_EMBED_SCHEMA",'-DCX_VERSION="0.1.0-dev"','-DNOMINMAX',
        "-DWIN32_LEAN_AND_MEAN","--diagnostic-facts="+str(old/"entry.diagnostics.json"),
        "--safety-report="+str(old/"entry.safety.jsonl"),"-c",str(source),"-o",str(old/"cx-main.o")]
    assert prior["argv"]==expected and prior["cwd"]==str(root)
    out=a.receipts.resolve()
    out.mkdir(parents=True,exist_ok=False)
    diag=out/"entry.diagnostics.json";safety=out/"entry.safety.jsonl";obj=out/"cx-main.o";trace=out/"entry.trace"
    argv=list(expected)
    argv[27]="--diagnostic-facts="+str(diag);argv[28]="--safety-report="+str(safety);argv[32]=str(obj)
    assert [i for i,(x,y) in enumerate(zip(expected,argv)) if x!=y]==[27,28,32]
    cmd=["/usr/bin/strace","--kill-on-exit","-f","-q","-s","8192","-e",
         "trace=execve,execveat,connect,exit,exit_group","-o",str(trace),*argv]
    env={k:v for k,v in os.environ.items() if not k.startswith("CX_") and k not in
         ("GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","LD_LIBRARY_PATH")}
    env.update(HOME=str(out),LC_ALL="C",NO_COLOR="1")
    start=time.monotonic_ns()
    receipt={"argv":argv,"cwd":str(root),"priorArgvSource":str(prior_path),"changedArgvIndices":[27,28,32],
             "source":str(source),"sourceBytes":source.stat().st_size,"formatterHeader":str(formatter),
             "formatterHeaderBytes":formatter.stat().st_size,"nativeCompiles":1,"nativeLinks":0,
             "targetActions":0,"fullProductAccepted":False}
    try:
        q=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=180)
    except subprocess.TimeoutExpired as error:
        (out/"entry.stdout").write_bytes(error.stdout or b"")
        (out/"entry.stderr").write_bytes(error.stderr or b"")
        receipt.update(status="timeout-first-action",exitCode=None,elapsedNs=time.monotonic_ns()-start)
        (out/"observation.json").write_text(json.dumps(receipt,indent=2)+"\n")
        raise
    elapsed=time.monotonic_ns()-start
    (out/"entry.stdout").write_bytes(q.stdout);(out/"entry.stderr").write_bytes(q.stderr)
    receipt.update(exitCode=q.returncode,elapsedNs=elapsed,stdoutBytes=len(q.stdout),stderrBytes=len(q.stderr),
        traceBytes=trace.stat().st_size,objectExists=obj.exists(),objectBytes=obj.stat().st_size if obj.exists() else 0,
        diagnosticBytes=diag.stat().st_size if diag.exists() else 0,safetyBytes=safety.stat().st_size if safety.exists() else 0)
    # Preserve each real first outcome before validating its observation.
    (out/"observation.json").write_text(json.dumps(receipt,indent=2)+"\n")
    raw=trace.read_text()
    assert raw.count("execve(")==1 and "execveat(" not in raw and "connect(" not in raw
    if diag.exists():
        receipt["diagnostics"]=json.loads(diag.read_bytes())
    if obj.exists():
        with obj.open("rb") as f:receipt["elfHeader"]=f.read(20).hex()
    (out/"observation.json").write_text(json.dumps(receipt,indent=2)+"\n")
    print(json.dumps(receipt,indent=2))
    # A first compiler refusal is an observed frontier, never a test
    # pass/acceptance. Do not link, replay or try ordinary compilation.
    if q.returncode:
        assert not obj.exists()
    else:
        assert obj.exists() and receipt["elfHeader"].startswith("7f454c460201")


if __name__=="__main__":
    main()
