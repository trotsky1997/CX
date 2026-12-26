#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected bounded local loopback Native runtime through CX, without shell or outside peers."""
import argparse,json,os,re,subprocess,tempfile,time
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
    with tempfile.TemporaryDirectory(prefix="s36-network-sdk-",dir=a.work) as td:
        root=Path(td).resolve()
        def call(label,driver,cwd,args,status):
            trace=receipts/(label+".trace");tick=time.monotonic_ns()
            env={**os.environ,"CX_CXC":str(driver),"NO_COLOR":"1","LC_ALL":"C"}
            run=subprocess.run([a.strace,"-f","-s","32768","-e","trace=execve,openat,newfstatat,statx,socket,bind,listen,connect,accept,accept4,sendto,recvfrom,close,getsockname",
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
            ip=[line for line in raw.splitlines() if ("connect(" in line or "bind(" in line) and ("AF_INET" in line or "AF_INET6" in line)]
            if label=="selected-network-run":
                assert len(ip)==2,ip
                assert all('AF_INET,' in line and '127.0.0.1' in line for line in ip),ip
                assert any('bind(' in line and 'htons(0)' in line for line in ip),ip
                connect=next(line for line in ip if 'connect(' in line)
                port=re.search(r'sin_port=htons\((\d+)\)',connect)
                assert port and 0<int(port.group(1))<=65535,connect
                assert any('getsockname(' in line and '127.0.0.1' in line and
                           'sin_port=htons('+port.group(1)+')' in line for line in raw.splitlines()),connect
            else: assert not ip,ip
            observed.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-tick,
                "cxExecutions":1,"queries":len(queries),"compileActions":len(cmds),"linkActions":len(links),"targetRuns":len(targets)})
            return run,raw,queries,cmds,links,targets
        optional=cxc.parent.parent/"sysroot/usr/lib/cxc/network"
        run,raw,q,c,l,t=call("default-core",cxc,root,["toolchain","show"],0)
        core=json.loads(run.stdout)["nativeSdk"]
        assert core["profile"]=="native-network" and core["installedComponents"]==["core","network"]
        assert core["selectedComponents"]==["core"] and "network" not in core["components"]
        assert all(core["work"][key]==0 for key in ("networkHeaderFiles","networkHeaderBytes","networkArchiveBytes","networkArchiveMembers"))
        assert not c and not l and not t and len(q)==2
        assert not any(str(optional) in line for line in raw.splitlines() if "execve(" not in line)
        (receipts/"default.discovery.json").write_text(json.dumps(core))
        run,raw,q,c,l,t=call("network-selected",cxc,root,["toolchain","show","--component","network"],0)
        sdk=json.loads(run.stdout)["nativeSdk"];network=sdk["components"]["network"]
        assert sdk["selectedComponents"]==["core","network"] and sdk["capabilities"]["networkFoundationScope"]=="native-loopback-foundation-v1"
        assert network["kind"]=="native-loopback-runtime" and network["available"] is True
        header=optional/"include/cxc/network.h";archive=optional/"libcxrt-loopback.a"
        assert Path(network["header"])==header and Path(network["includePath"])==optional/"include" and Path(network["archive"])==archive
        assert network["headerExtentBytes"]==header.stat().st_size and network["archiveBytes"]==archive.stat().st_size and network["archiveMembers"]==1
        assert sdk["work"]["networkHeaderFiles"]==1 and sdk["work"]["networkHeaderBytes"]==0
        assert sdk["work"]["networkArchiveBytes"]==archive.stat().st_size and sdk["work"]["networkArchiveMembers"]==1
        assert len(q)==2 and not c and not l and not t
        (receipts/"selected.discovery.json").write_text(json.dumps(sdk))
        run,raw,q,c,l,t=call("old-sdk-refused",old,root,["toolchain","show","--component","network"],None)
        assert not c and not l and not t and "native-loopback-foundation-v1" in run.stdout+run.stderr
        run,raw,q,c,l,t=call("conflicting-selection",cxc,root,["toolchain","show","--component","network","--component","system"],None)
        assert not q and not c and not l and not t
        run,raw,q,c,l,t=call("prior-system-selected",old,root,["toolchain","show","--component","system"],0)
        previous=json.loads(run.stdout)["nativeSdk"]
        assert previous["profile"]=="native-system" and previous["selectedComponents"]==["core","system"]
        assert len(q)==2 and not c and not l and not t
        app=root/"network-app";app.mkdir()
        desc='[package]\nname="network-app"\nversion="1.0.0"\ncpp=23\n[native]\nkind="app"\noutput="network-app"\nmodules=false\nsources=["main.cpp"]\nsdk-component="network"\n'
        source=r'''#include <cxc/network.h>
int main() {
    unsigned port=0u;
    int listener=cx_net_listen(&port);
    if(listener<0||port==0u)return 1;
    int client=cx_net_connect(listener,2000u);
    if(client<0)return 2;
    int server=cx_net_accept(listener,2000u);
    if(server<0)return 3;
    unsigned char sent[3]={0,42,255};
    if(cx_net_send(client,sent,3u)!=3)return 4;
    unsigned char got[3]={0,0,0};
    if(cx_net_recv(server,got,3u)!=3)return 5;
    if(cx_net_close(server)!=0||cx_net_close(client)!=0||cx_net_close(listener)!=0)return 6;
    if(got[0]!=0||got[1]!=42||got[2]!=255)return 7;
    return 42;
}
'''
        (app/"cx.toml").write_text(desc);(app/"main.cpp").write_text(source)
        run,raw,q,c,l,t=call("selected-network-run",cxc,app,["run","--mode","ordinary-native","--offline"],42)
        assert len(c)==len(l)==len(t)==1 and len(q)==2
        assert "--sdk-component=network" in c[0]["argv"] and "--sdk-component=network" in l[0]["argv"] and "--strict" not in c[0]["argv"]
        data=json.loads(run.stdout);assert data["exitCode"]==42 and data["nativePackageMode"]=="ordinary-native"
        assert data["compiler"]["nativeSdk"]["selectedComponents"]==["core","network"]
        [unit]=data["units"];dep=unit["dependencyFacts"]
        assert str(header) in {x["path"] for x in dep["inputs"]}
        [detail]=data["build"]["linkDetails"].values();facts=detail["nativeLink"];proof=facts["proof"]
        assert proof["accepted"] and proof["validatedImage"] and proof["validatedInputs"]
        assert proof["sdkNetworkArchive"]==str(archive) and proof["sdkNetworkMembersDecoded"]==proof["sdkNetworkMembersSelected"]==1
        assert proof["executableBytes"]==t[0].stat().st_size
        assert "listen(" in raw and ("accept(" in raw or "accept4(" in raw)
        assert "sendto(" in raw and "recvfrom(" in raw
        (receipts/"selected.link.json").write_text(json.dumps(facts))
        product=t[0].read_bytes()
        run,raw,q,c,l,t=call("strict-network-refused",cxc,app,["run","--offline"],None)
        assert not q and not c and not l and not t and "ordinary-native" in run.stdout+run.stderr
        # The unchanged prior product may remain, but must not be executed.
        prior=Path(data["executable"])
        assert prior.is_file() and prior.read_bytes()==product
        missing=root/"unselected-app";missing.mkdir()
        (missing/"cx.toml").write_text(desc.replace('network-app','unselected-app').replace('sdk-component="network"\n',''))
        (missing/"main.cpp").write_text(source)
        run,raw,q,c,l,t=call("unselected-header-refused",cxc,missing,["run","--offline"],None)
        assert len(c)==1 and not l and not t and "--sdk-component=network" not in c[0]["argv"]
        assert not any(str(optional) in line for line in raw.splitlines() if "execve(" not in line)
        print(json.dumps({"observations":observed,"defaultWork":core["work"],"selectedWork":sdk["work"],
              "objectBytes":unit["objectBytes"],"dependencyFacts":dep,"linkProof":proof,"payloadPredicateBytes":3}))
if __name__=="__main__":main()
