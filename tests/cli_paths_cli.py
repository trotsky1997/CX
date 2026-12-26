#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real canonical CX parsing, Native scaffolds and actual process instrumentation."""
import argparse, json, os, re, subprocess, tempfile, time
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True)
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1"}
    with tempfile.TemporaryDirectory(dir=a.work) as name:
        root=Path(name);logs=root/"traces";logs.mkdir();observations=[]
        def call(cwd,*tokens,status=0,machine=True):
            log=logs/(str(len(observations))+".exec")
            start=time.monotonic_ns()
            r=subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(log),str(cx),*tokens],
                             cwd=cwd,env=env,capture_output=True,text=True,timeout=180)
            rows=[row for row in log.read_text().splitlines() if "execve(" in row and re.search(r"= 0$",row)]
            observations.append({"args":tokens,"exitCode":r.returncode,"elapsedNs":time.monotonic_ns()-start,"exec":rows})
            assert r.returncode==status,(tokens,r.returncode,r.stdout,r.stderr)
            assert not any(re.search(r'execve\("[^"]*/(?:cc1plus|cc1|g\+\+|clang(?:\+\+)?)["-]',row) for row in rows),rows
            return json.loads(r.stdout) if machine else r.stdout,rows
        # Real rejected legacy commands, not a comparison against any old binary.
        for token in ("show","schema","config","plan","info","search","target","metadata","why","tree","pack","fetch","catalog","patterns","inspect","toolchain"):
            err,rows=call(root,token,"--json",status=106)
            assert err["format"]=="cx-error/1" and err["command"]==token and len(rows)==1,(err,rows)
        root_help,_=call(root,"--json","--help")
        for args in (("--json","pkg","info","--help"),("pkg","--json","info","--help"),("pkg","info","--help","--json")):
            leaf,rows=call(root,*args)
            assert leaf["commands"][0]["path"]==["pkg","info"] and leaf["work"]["registeredCommands"]==1 and len(rows)==1
        no_help,rows=call(root,"project","schema","--absent","--help","--json",status=109)
        assert no_help["command"]=="project schema" and len(rows)==1
        bad,rows=call(root,"project","generate","plan","--from","--json","--help",status=114)
        assert bad["command"]=="project generate" and len(rows)==1
        for flags in (("toolchain","show","verify","some-sdk","--json"),("build","--strict","--json"),
                      ("build","--compiler","gcc","--json"),("new","bad","--cpp2","--json")):
            code=105 if "--compiler" in flags else 109
            bad,rows=call(root,*flags,status=code)
            assert bad["format"]=="cx-error/1" and len(rows)==1
        assert not (root/"bad").exists()
        machine,_=call(root,"--json=maybe","build",status=104)
        assert machine["exitCode"]==104
        human,_=call(root,"--json","--json=false","--help",machine=False)
        assert "COMMANDS" in human
        overflow,_=call(root,"--json","build",*(["--offline"]*4096),status=109)
        assert "4096" in overflow["error"]["message"]
        schema,_=call(root,"project","schema","--json")
        assert "$defs" in schema
        assert not list(root.glob("cx.toml")) and not (root/".cx").exists()
        # Native-ready scaffolds are actual products, not diagrams or templates
        # requiring unavailable Hosted standard library headers.
        created,rows=call(root,"new","demo","--json")
        demo=root/"demo";assert created["kind"]=="application" and len(rows)==1
        assert "[native]" in (demo/"cx.toml").read_text() and "<print>" not in (demo/"src/main.cpp").read_text()
        build,rows=call(demo,"build","--offline","--json","-j1")
        data=build.get("data",build);unit=data["units"][0]
        assert unit["nativeSafety"]["summary"]["accepted"] is True and Path(unit["object"]).is_file()
        assert sum('"-c"' in row and str(cxc) in row for row in rows)==1
        run,rows=call(root,"-C",str(demo),"run","--offline","--json","-j1")
        assert run["exitCode"]==0 and any(f'execve("{run["executable"]}"' in row for row in rows)
        existing=root/"retained";(existing/"src").mkdir(parents=True)
        source=existing/"src/main.cpp";source.write_text("int main(){return 0;}\n")
        call(existing,"init","--json")
        assert source.read_text()=="int main(){return 0;}\n"
        error,_=call(existing,"init","--json",status=1);assert error["error"]["code"]=="exists"
        assert source.read_text()=="int main(){return 0;}\n"
        provider,rows=call(root,"new","provider","--lib","--json")
        assert provider["kind"]=="module-provider" and len(rows)==1
        built,rows=call(root/"provider","build","--offline","--json","-j1")
        data=built.get("data",built)
        assert data["providerOnly"] and Path(data["outputs"]["bmi"]).is_file() and Path(data["outputs"]["object"]).is_file()
        assert not any("--linker=cxclinker" in row for row in rows)
        workspace,rows=call(root,"new","work","--workspace","--json")
        assert workspace["kind"]=="workspace" and len(rows)==1
        checked,rows=call(root/"work","run","-p","app","--offline","--json","-j1")
        assert checked["exitCode"]==0
        tested,rows=call(root/"work","test","-p","checks","--offline","--json","-j1")
        assert tested["passed"]==1 and tested["failed"]==0 and tested["skipped"]==0,tested
        assert any('"-c"' in row and str(cxc) in row for row in rows)
        print(json.dumps({"canonicalDiscovery":root_help["work"],"actualScaffoldRun":run["exitCode"],
                          "providerOnly":True,"workspacePassed":tested["passed"],"observations":observations}))
if __name__=="__main__":main()
