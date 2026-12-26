#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",type=Path,required=True)
    parser.add_argument("--work",type=Path,required=True)
    parser.add_argument("--strace",default="strace")
    opt=parser.parse_args();cx=opt.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s24-native-executor-",dir=opt.work) as td:
        base=Path(td);root=base/"workspace";root.mkdir()
        (root/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\nlib="lib"\napp="app"\nchecks="checks"\nunused="unused"\n')
        members={
            "lib":("static",'extern "C" int answer(){return 42;}\n',""),
            "app":("app",'#include "decl.hpp"\nint main(){return answer();}\n','[dependencies]\nlib="workspace"\n'),
            "checks":("test",'extern "C" int answer();\nint main(){return answer()==42?0:1;}\n','[dependencies]\nlib="workspace"\n'),
            "unused":("static",'#error unselected package compiled\n',"")}
        for name,(kind,src,deps) in members.items():
            d=root/name;d.mkdir()
            (d/"main.cpp").write_text(src)
            extras='[native.common]\nincludes=["app"]\n' if name=="app" else ""
            (d/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="0.1.0"\ncpp=26\n[toolchain]\ncompiler="cxc"\n'+deps+
                f'[native]\nkind="{kind}"\nmodules=false\nsources=["{name}/main.cpp"]\n'+extras)
        (root/"app/decl.hpp").write_text('extern "C" int answer();\n')
        observations=[]
        def call(*args,status=0):
            trace=base/f"trace-{len(observations)}"
            before=time.monotonic_ns()
            r=subprocess.run([opt.strace,"-f","-e","trace=execve","-s","8192","-o",str(trace),str(cx),*args,"--json"],
                 cwd=root,env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=90)
            rows=[l for l in trace.read_text().splitlines() if "execve(" in l and re.search(r"= 0$",l)]
            assert r.returncode==status,(args,r.returncode,r.stdout,r.stderr)
            result=json.loads(r.stdout)
            observations.append({"args":args,"exitCode":r.returncode,"elapsedNs":time.monotonic_ns()-before,"exec":rows})
            assert all("cc1plus" not in l and "clang++" not in l and "--backend=gcc" not in l for l in rows),rows
            return result,rows
        def actions(report,rows,name):
            assert report["nativePackageMode"]=="ordinary-native" and "nativeSafety" not in report,report
            graph=report["nativeSchedule"];assert graph["status"]=="succeeded",graph
            actions={x["id"]:x for x in graph["actions"]}
            assert set(actions)=={"product/lib","product/"+name,"link/"+name},actions
            assert graph["plannedActions"]==graph["started"]==graph["succeeded"]==3
            assert graph["failed"]==graph["skipped"]==0 and graph["peakActive"]==1
            assert actions["product/lib"]["finishUs"]<=actions["product/"+name]["startUs"]
            assert actions["product/"+name]["finishUs"]<=actions["link/"+name]["startUs"]
            assert set(report["packageObjects"])=={"lib",name}
            assert len(report["units"])==2 and all(x["mode"]=="ordinary-native" for x in report["units"])
            compiles=[l for l in rows if '"-c"' in l and '"--backend=native"' in l]
            links=[l for l in rows if '"--linker=cxclinker"' in l]
            assert len(compiles)==2 and len(links)==1 and all('"--strict"' not in l for l in compiles)
            for unit in report["units"]:
                obj=Path(unit["object"]);assert obj.is_file() and obj.stat().st_size==unit["objectBytes"]
                assert any(unit["stagedObject"] in l for l in compiles) and unit["stagedObject"] in links[0]
                assert unit["package"] in report["packageObjects"] and str(obj) in report["packageObjects"][unit["package"]]
            return graph
        rejected,rows=call("build","-p","app","--offline","-j1",status=1)
        assert not any('"-c"' in l or '"--linker=cxclinker"' in l for l in rows),rows
        nooffline,rows=call("build","-p","app","--mode","ordinary-native","-j1",status=1)
        assert nooffline["error"]["code"]=="dag" and len(rows)==1
        common=("--offline","--mode","ordinary-native","-j1")
        run,rows=call("run","-p","app",*common,status=42)
        assert run["exitCode"]==42
        schedule=actions(run,rows,"app")
        assert any(f'execve("{run["executable"]}"' in l for l in rows)
        assert all("unused/main.cpp" not in l for l in rows)
        assert any('"-I"' in l and str(root/"app") in l for l in rows)
        tested,rows=call("test","-p","checks",*common)
        assert tested["passed"]==1 and tested["failed"]==0,tested
        testschedule=actions(tested["build"],rows,"checks")
        assert any(f'execve("{tested["build"]["outputs"]["checks"]}"' in l for l in rows)
        print(json.dumps({"run":run,"test":tested,"schedule":schedule,"testSchedule":testschedule,
                          "observations":observations}))
if __name__=="__main__":main()
