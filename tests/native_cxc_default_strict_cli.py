#!/usr/bin/env python3
"""True native-scoped Strict application: accepted reports, actual execution, refusal."""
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
cx=a.cx.resolve();cxc=a.cxc.resolve()
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1"}
manifest="""[package]
name = "native-scalar-profile"
version = "0.1.0"
cpp = 26
[toolchain]
compiler = "cxc"
[native]
kind = "app"
modules = false
output = "native-scalar-profile"
sources = ["main.cpp"]
"""
with tempfile.TemporaryDirectory(prefix="native-strict-profile-",dir=a.work) as tmp:
    root=Path(tmp)
    def project(label,source):
        d=root/label;d.mkdir()
        (d/"cx.toml").write_text(manifest)
        (d/"main.cpp").write_text(source)
        return d
    def call(d,*args,trace,check=True):
        command=[str(cx),*args]
        output=d/trace
        return subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(output),*command],
                              cwd=d,env=env,text=True,capture_output=True,timeout=180,check=check)
    def verify_trace(d,name,linked):
        records=[row for row in (d/name).read_text().splitlines()
                 if 'execve(' in row and re.search(r'= 0$',row)]
        for row in records:
            executable=Path(re.search(r'execve\("([^"]+)"',row).group(1)).name
            assert not re.search(r"(?:^|-)(?:cc1plus|cc1|clang(?:\+\+)?|g\+\+)(?:$|[-0-9])",executable),row
            assert "-print-search-dirs" not in row and "--dependency-file=" not in row,row
            if f'execve("{cxc}"' in row: assert '"--backend=native"' in row,row
        actual=[row for row in records if f'execve("{cxc}"' in row and '"-c"' in row]
        assert len(actual)==1 and '"--strict"' in actual[0] and "--safety-report=" in actual[0],records
        assert '"--backend=native"' in actual[0],actual
        assert any('"--linker=cxclinker"' in row for row in records)==linked,records
        return records
    pos=project("positive", """namespace calc { int answer() { int n=41; n=42; return n; } }
int main(){return calc::answer();}
""")
    # Native scope allows only what its typed rules prove, with no GCC frontend.
    res=call(pos,"build","--offline","--json","-j1",trace="build.exec")
    doc=json.loads(res.stdout);report=doc.get("data",doc)
    assert report["nativeSafety"]=={"scope":"native-scalar-scope-v1","fullStrict":False,"frontend":"CXCfronted"},report
    assert report["compiled"]==1 and len(report["units"])==1,report
    evidence=report["units"][0]["nativeSafety"]
    assert evidence["policy"]["schema"]=="cxc.native.safety.v1",evidence
    assert evidence["summary"]["accepted"] and evidence["summary"]["errors"]==0 and evidence["summary"]["unsafe"]==0,evidence
    exe=Path(next(iter(report["outputs"].values())))
    assert exe.read_bytes()[:4]==b"\x7fELF" and subprocess.run([str(exe)],cwd=pos).returncode==42
    build_records=verify_trace(pos,"build.exec",True)
    run=call(pos,"run","--offline",trace="run.exec",check=False)
    assert run.returncode==42,run
    run_records=verify_trace(pos,"run.exec",True)
    # Real source diagnostics reject, with no linking or execution.
    bad=project("uninitialized","int main(){int value; return value;}\n")
    res=call(bad,"build","--offline","-j1",trace="bad.exec",check=False)
    assert res.returncode!=0 and "CXN1003" in res.stderr+res.stdout,res
    bad_records=verify_trace(bad,"bad.exec",False)
    assert not any(bad.rglob("*.o")),list(bad.rglob("*.o"))
    aggregate=project("aggregate","struct Pair { int first; int second; };\nint main(){Pair v{1,2};return v.first;}\n")
    res=call(aggregate,"build","--offline","-j1",trace="unknown.exec",check=False)
    assert res.returncode!=0 and "CXN0001" in res.stderr+res.stdout,res
    unknown_records=verify_trace(aggregate,"unknown.exec",False)
    assert not any(aggregate.rglob("*.o")),list(aggregate.rglob("*.o"))
    for flags in [("--native",),("--native-strict",),("--strict",),("--compiler","gcc")]:
        res=call(pos,"build",*flags,"--offline",trace="conflict.exec",check=False)
        assert res.returncode!=0,res
    if a.hosted_cxc:
        command=[a.strace,"-f","-e","trace=execve","-s","8192","-o",str(pos/"hosted.exec"),
                 str(cx),"build","--offline"]
        res=subprocess.run(command,cwd=pos,env={**env,"CX_CXC":str(a.hosted_cxc.resolve())},
                           text=True,capture_output=True,timeout=180)
        assert res.returncode!=0 and "independent CXCfronted SDK" in res.stderr+res.stdout,res
        trace=(pos/"hosted.exec").read_text()
        assert "-print-prog-name" not in trace and "-dumpfullversion" not in trace and "-print-search-dirs" not in trace,trace
    print(json.dumps({"profile":report["nativeSafety"],"summary":evidence["summary"],
                     "programExit":42,"uninitializedRejected":True,"aggregateUnknownRejected":True,
                     "noFullStrictDowngrade":True,"nativeSafeDefault":True,"execReceipts":build_records+run_records+bad_records+unknown_records}))
