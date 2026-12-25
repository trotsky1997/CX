#!/usr/bin/env python3
"""S02 prerequisite: real CX build/run with CXCfronted only and actual exec receipts."""
import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path

p=argparse.ArgumentParser()
p.add_argument("--cx",type=Path,required=True)
p.add_argument("--cxc",type=Path,required=True)
p.add_argument("--work",type=Path)
p.add_argument("--strace",default="strace")
p.add_argument("--hosted-cxc",type=Path)
a=p.parse_args()
cx=a.cx.resolve()
cxc=a.cxc.resolve()
with tempfile.TemporaryDirectory(prefix="native-source-only-",dir=a.work) as tmp:
    root=Path(tmp)
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1"}
    info=json.loads(subprocess.check_output([str(cxc),"--version","--json"],env=env,text=True))
    assert info["backend"]=="native" and info["inProcess"] and info["gnuDriver"] is None,info
    manifest="""[package]
name = "native-source-only"
version = "0.1.0"
cpp = 26
[toolchain]
compiler = "cxc"
[native]
kind = "app"
modules = false
output = "native-source-only"
sources = ["a.cpp", "main.cpp"]
"""
    (root/"cx.toml").write_text(manifest)
    (root/"local.hpp").write_text("#pragma once\n#define EXPECTED 42\n")
    (root/"a.cpp").write_text('#include "local.hpp"\nint answer(){return EXPECTED-1;}\n')
    (root/"main.cpp").write_text('#include "local.hpp"\nint answer();\nint main(){return answer()+1==EXPECTED?0:1;}\n')
    def call(*args,trace=None,env=env,check=True):
        cmd=[str(cx),*args]
        if trace:
            cmd=[a.strace,"-f","-e","trace=execve","-s","8192","-o",str(root/trace),*cmd]
        return subprocess.run(cmd,env=env,cwd=root,text=True,capture_output=True,timeout=180,check=check)
    res=call("build","--native","--offline","--json","-j2",trace="build.exec")
    report=json.loads(res.stdout)
    summary=report.get("data",report)
    compiler=summary["compiler"]
    assert compiler["family"]=="cxc" and compiler["engine"]=="native",compiler
    assert compiler["engineVersion"] is None and "hostedEngineVersion" not in compiler,compiler
    assert compiler["frontend"]=="CXCfronted" and compiler["frontendIdentityScope"]=="native-cxc-in-process",compiler
    assert summary["compiled"]==2,summary
    assert len(summary["outputs"])==1,summary
    details=json.dumps(summary["linkDetails"])
    assert "native-link-input-receipt-unavailable" in details and '"cacheable": false' in details,details
    exe=Path(next(iter(summary["outputs"].values())))
    assert exe.read_bytes()[:4]==b"\x7fELF" and subprocess.run([str(exe)],cwd=root).returncode==0
    call("run","--native","--offline",trace="run.exec")
    records=(root/"build.exec").read_text()+(root/"run.exec").read_text()
    actual=[row for row in records.splitlines() if "execve(" in row and re.search(r"= 0$",row)]
    # Trace is the actual process tree; no simulated compiler or GNU C++ front end.
    frontend_files=[]
    for row in actual:
        executable=Path(re.search(r'execve\("([^"]+)"',row).group(1)).name
        assert not re.search(r"(?:^|-)(?:cc1plus|cc1|clang(?:\+\+)?|g\+\+)(?:$|[-0-9])",executable),row
        if f'execve("{cxc}"' in row:
            assert '"--backend=native"' in row or '"--version"' in row,row
            assert not any(flag in row for flag in ("-print-search-dirs","-print-prog-name","-dumpmachine","-dumpfullversion","--dependency-file=")),row
            if '"-c"' in row:
                assert '"-nostdinc"' in row and '"-nostdinc++"' in row,row
                frontend_files.extend(name for name in ("a.cpp","main.cpp") if f'/{name}"' in row or f'"{name}"' in row)
    assert sorted(frontend_files)==["a.cpp","main.cpp"],actual
    assert any(f'execve("{cxc}"' in row and '"--linker=cxclinker"' in row for row in actual),actual
    bad=call("build","--native","--compiler","gcc","--offline",check=False)
    assert bad.returncode!=0 and "--native" in bad.stderr+bad.stdout,bad
    if a.hosted_cxc:
        bad=call("build","--native","--offline",env={**env,"CX_CXC":str(a.hosted_cxc.resolve())},check=False)
        assert bad.returncode!=0 and "independent Native CXC SDK" in bad.stderr+bad.stdout,bad
    (root/"cx.toml").write_text(manifest.replace("modules = false","modules = true"))
    bad=call("build","--native","--offline",check=False)
    assert bad.returncode!=0,bad
    print(json.dumps({"frontend":compiler["frontend"],"actualCxcSources":sorted(frontend_files),
                      "nativeObjects":summary["compiled"],"linkedElf":True,"runExit":0,
                      "outsideScopeRejected":True,"execReceipts":actual},ensure_ascii=False))
