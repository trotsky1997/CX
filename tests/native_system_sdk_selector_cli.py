#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected local Native system runtime through CX, without shell or network."""
import argparse,json,os,subprocess,tempfile,time
from pathlib import Path
from s01_native_first_dogfood_cli import exec_receipts,absolute

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True);p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--old-cxc",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--receipts",type=Path,required=True);p.add_argument("--strace",default="strace")
    a=p.parse_args();cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);old=a.old_cxc.resolve(strict=True)
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve();observed=[]
    with tempfile.TemporaryDirectory(prefix="s35-system-sdk-",dir=a.work) as td:
        root=Path(td).resolve()
        def call(label,driver,cwd,args,status):
            trace=receipts/(label+".trace");tick=time.monotonic_ns()
            env={**os.environ,"CX_CXC":str(driver),"NO_COLOR":"1","LC_ALL":"C"}
            run=subprocess.run([a.strace,"-f","-s","32768","-e","trace=execve,openat,newfstatat,statx,connect,fsync",
                "-o",str(trace),str(cx),*args,"--json"],cwd=cwd,env=env,capture_output=True,text=True,timeout=180)
            raw=trace.read_text();(receipts/(label+".stdout")).write_text(run.stdout);(receipts/(label+".stderr")).write_text(run.stderr)
            assert run.returncode==status if status is not None else run.returncode!=0,(label,run.returncode,run.stdout,run.stderr)
            rows=exec_receipts(raw);cmds=[];links=[];queries=[];targets=[]
            for row in rows:
                exe=absolute(row["exe"],cwd);argv=row["argv"]
                if exe==cx:continue
                if exe==driver:
                    if "-c" in argv:
                        assert "--backend=native" in argv and "--compile-device=cpu" in argv
                        cmds.append(row)
                    elif "--linker=cxclinker" in argv:
                        assert "--backend=native" in argv
                        links.append(row)
                    else:
                        assert "--version" in argv or "sdk" in argv,row
                        queries.append(row)
                else:
                    assert exe.is_relative_to(cwd),row;targets.append(exe)
            assert sum(absolute(row["exe"],cwd)==cx for row in rows)==1
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in raw.splitlines())
            observed.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-tick,
                "cxExecutions":1,"queries":len(queries),"compileActions":len(cmds),"linkActions":len(links),"targetRuns":len(targets)})
            return run,raw,queries,cmds,links,targets
        optional=cxc.parent.parent/"sysroot/usr/lib/cxc/system"
        run,raw,q,c,l,t=call("default-core",cxc,root,["toolchain","show"],0)
        core=json.loads(run.stdout)["nativeSdk"]
        assert core["profile"]=="native-system" and core["installedComponents"]==["core","system"]
        assert core["selectedComponents"]==["core"] and "system" not in core["components"]
        assert all(core["work"][key]==0 for key in ("systemHeaderFiles","systemHeaderBytes","systemArchiveBytes","systemArchiveMembers"))
        assert not c and not l and not t and len(q)==2
        assert not any(str(optional) in line for line in raw.splitlines() if "execve(" not in line)
        (receipts/"default.discovery.json").write_text(json.dumps(core))
        run,raw,q,c,l,t=call("system-selected",cxc,root,["toolchain","show","--component","system"],0)
        sdk=json.loads(run.stdout)["nativeSdk"];system=sdk["components"]["system"]
        assert sdk["selectedComponents"]==["core","system"] and sdk["capabilities"]["systemFoundationScope"]=="native-system-foundation-v1"
        assert system["kind"]=="native-system-runtime" and system["available"] is True
        header=optional/"include/cxc/system.h";archive=optional/"libcxrt-system.a"
        assert Path(system["header"])==header and Path(system["includePath"])==optional/"include" and Path(system["archive"])==archive
        assert system["headerExtentBytes"]==header.stat().st_size and system["archiveBytes"]==archive.stat().st_size and system["archiveMembers"]==1
        assert sdk["work"]["systemHeaderFiles"]==1 and sdk["work"]["systemHeaderBytes"]==0
        assert sdk["work"]["systemArchiveBytes"]==archive.stat().st_size and sdk["work"]["systemArchiveMembers"]==1
        assert len(q)==2 and not c and not l and not t
        (receipts/"selected.discovery.json").write_text(json.dumps(sdk))
        run,raw,q,c,l,t=call("old-sdk-refused",old,root,["toolchain","show","--component","system"],None)
        assert not c and not l and not t and "native-system-foundation-v1" in run.stdout+run.stderr
        run,raw,q,c,l,t=call("conflicting-selection",cxc,root,["toolchain","show","--component","system","--component","core-headers"],None)
        assert not q and not c and not l and not t
        app=root/"system-app";app.mkdir()
        desc='[package]\nname="system-app"\nversion="1.0.0"\ncpp=23\n[native]\nkind="app"\noutput="system-app"\nmodules=false\nsources=["main.cpp"]\nsdk-component="system"\n'
        source=r'''#include <cxc/system.h>
int main() {
    int dir=cx_sys_fs_open_dir(".");
    if(dir<0)return 1;
    int f=cx_sys_fs_open_exclusive(dir,"selector-owned.bin");
    if(f<0)return 2;
    unsigned char b[3]={0,42,255};
    if(cx_sys_fs_write(f,b,3u)!=3||cx_sys_fs_sync(f)!=0||cx_sys_fs_close(f)!=0)return 3;
    int r=cx_sys_fs_open_read(dir,"selector-owned.bin");
    if(r<0)return 4;
    unsigned char got[3]={0,0,0};
    if(cx_sys_fs_read(r,got,3u)!=3||cx_sys_fs_close(r)!=0||cx_sys_fs_close(dir)!=0)return 5;
    if(got[0]!=0||got[1]!=42||got[2]!=255)return 6;
    return 42;
}
'''
        (app/"cx.toml").write_text(desc);(app/"main.cpp").write_text(source)
        run,raw,q,c,l,t=call("selected-system-run",cxc,app,["run","--mode","ordinary-native","--offline"],42)
        assert len(c)==len(l)==len(t)==1 and len(q)==2
        assert "--sdk-component=system" in c[0]["argv"] and "--sdk-component=system" in l[0]["argv"] and "--strict" not in c[0]["argv"]
        data=json.loads(run.stdout);assert data["exitCode"]==42 and data["nativePackageMode"]=="ordinary-native"
        assert data["compiler"]["nativeSdk"]["selectedComponents"]==["core","system"]
        [unit]=data["units"];dep=unit["dependencyFacts"]
        assert str(header) in {x["path"] for x in dep["inputs"]}
        [detail]=data["build"]["linkDetails"].values();facts=detail["nativeLink"];proof=facts["proof"]
        assert proof["accepted"] and proof["validatedImage"] and proof["validatedInputs"]
        assert proof["sdkSystemArchive"]==str(archive) and proof["sdkSystemMembersDecoded"]==proof["sdkSystemMembersSelected"]==1
        assert proof["executableBytes"]==t[0].stat().st_size and (app/"selector-owned.bin").read_bytes()==bytes([0,42,255])
        assert "selector-owned.bin" in raw and "fsync(" in raw
        (receipts/"selected.link.json").write_text(json.dumps(facts))
        product=t[0].read_bytes();owned=(app/"selector-owned.bin").read_bytes()
        run,raw,q,c,l,t=call("strict-system-refused",cxc,app,["run","--offline"],None)
        assert not q and not c and not l and not t and "ordinary-native" in run.stdout+run.stderr
        assert (app/"selector-owned.bin").read_bytes()==owned
        # The unchanged prior product may remain, but must not be executed.
        prior=Path(data["executable"])
        assert prior.is_file() and prior.read_bytes()==product
        missing=root/"unselected-app";missing.mkdir()
        (missing/"cx.toml").write_text(desc.replace('system-app','unselected-app').replace('sdk-component="system"\n',''))
        (missing/"main.cpp").write_text(source)
        run,raw,q,c,l,t=call("unselected-header-refused",cxc,missing,["run","--offline"],None)
        assert len(c)==1 and not l and not t and "--sdk-component=system" not in c[0]["argv"]
        assert not (missing/"selector-owned.bin").exists()
        assert not any(str(optional) in line for line in raw.splitlines() if "execve(" not in line)
        print(json.dumps({"observations":observed,"defaultWork":core["work"],"selectedWork":sdk["work"],
              "objectBytes":unit["objectBytes"],"dependencyFacts":dep,"linkProof":proof,"fileBytes":len(owned)}))
if __name__=="__main__":main()
