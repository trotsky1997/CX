#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real fixed local loopback stream, bounded partial transfer/readiness and cleanup."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute,exec_receipts
from s15_native_sdk_trace import step
from s30_native_scalar_result_cli import elf_kind


def observe(trace):
    created = set()
    closed = set()
    bind_rows = []
    connect_rows = []
    accepts = []
    ports = []
    send_counts = []
    receive_counts = []
    timeouts = []
    shutdowns = []
    socket_calls = 0
    listener_fd = None
    for line in trace.splitlines():
        # One single traced process, no shell or child. The PID prefix is
        # optional across strace versions; remove only that numeric prefix.
        line = re.sub(r"^\d+\s+","",line)
        if line.startswith("socket("):
            assert "AF_INET," in line and "SOCK_STREAM" in line, line
            socket_calls += 1
            match=re.search(r'\)\s+=\s+(\d+)(?:\s|$)',line)
            if match:
                fd=int(match.group(1));assert fd not in created, line
                created.add(fd)
        if line.startswith("bind("):
            assert 'AF_INET' in line and '127.0.0.1' in line and 'htons(0)' in line, line
            bind_rows.append(line)
            bound=re.match(r'bind\((\d+),',line)
            assert bound and listener_fd is None,line
            listener_fd=int(bound.group(1))
        if line.startswith(("getsockname(","getpeername(")) and 'AF_INET' in line:
            assert '127.0.0.1' in line,line
            port=re.search(r'htons\((\d+)\)',line)
            if line.startswith(f"getsockname({listener_fd},") and port and re.search(r'=\s+0(?:\s|$)',line):
                ports.append(int(port.group(1)))
        if line.startswith("connect("):
            assert 'AF_INET' in line and '127.0.0.1' in line,line
            connect_rows.append(line)
        if line.startswith(("accept(","accept4(")):
            match=re.search(r'\)\s+=\s+(\d+)(?:\s|$)',line)
            if match:
                fd=int(match.group(1));assert fd not in created,line
                created.add(fd);accepts.append(line)
        if line.startswith(("sendto(","sendmsg(")):
            match=re.search(r'\)\s+=\s+(\d+)(?:\s|$)',line)
            if match:send_counts.append(int(match.group(1)))
        if line.startswith(("recvfrom(","recvmsg(")):
            match=re.search(r'\)\s+=\s+(\d+)(?:\s|$)',line)
            if match:receive_counts.append(int(match.group(1)))
        if line.startswith(("poll(","ppoll(")) and re.search(r'=\s+0(?:\s|$)',line):
            timeouts.append(line)
        if line.startswith("shutdown("):
            assert 'SHUT_WR' in line and re.search(r'=\s+0(?:\s|$)',line),line
            shutdowns.append(line)
        match=re.match(r'close\((\d+)\)\s+=\s+0(?:\s|$)',line)
        if match and int(match.group(1)) in created:
            fd=int(match.group(1));assert fd not in closed,line
            closed.add(fd)
    assert socket_calls==2 and len(created)==3 and created==closed,(socket_calls,created,closed)
    assert len(bind_rows)==len(connect_rows)==len(accepts)==1
    assert ports and len(set(ports))==1 and 0<ports[0]<=65535,ports
    assert f'htons({ports[0]})' in connect_rows[0],connect_rows
    assert sum(send_counts)==sum(receive_counts)==11,(send_counts,receive_counts)
    assert receive_counts.count(0)==2 and len([x for x in receive_counts if x>0])>=5,receive_counts
    assert all(0<=x<=3 for x in receive_counts),receive_counts
    assert len(shutdowns)==2 and len(timeouts)>=2,(shutdowns,timeouts)
    return {"socketCalls":socket_calls,"openedSockets":len(created),"closedSockets":len(closed),
            "unclosedObservedSockets":len(created-closed),"boundPort":ports[0],
            "binds":len(bind_rows),"connects":len(connect_rows),"accepted":len(accepts),
            "sendCounts":send_counts,"receiveCounts":receive_counts,
            "sentBytes":sum(send_counts),"receivedBytes":sum(receive_counts),
            "eofReads":receive_counts.count(0),"observedPollTimeouts":len(timeouts),
            "writeShutdowns":len(shutdowns)}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",required=True,type=Path)
    p.add_argument("--work",required=True,type=Path)
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    driver=a.cxc.resolve(strict=True);sdk=driver.parent.parent
    tests=Path(__file__).resolve().parent;support=tests.parent/"support"
    src=tests/"fixtures/s36-native-loopback/stream.cpp"
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve()
    env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"}
    actions=[];started=time.monotonic_ns()
    with tempfile.TemporaryDirectory(prefix="s36-native-loopback-",dir=a.work) as td:
        root=Path(td).resolve()
        base=[driver,"--backend=native","--compile-device=cpu","--target=linux",
              f"--sysroot={sdk/'sysroot'}","--sdk-component=network"]
        def build(label,argv):
            before=time.monotonic_ns()
            r,rows=step(label,a.strace,argv,root,env,receipts)
            assert r.returncode==0,(label,r)
            assert len(rows)==1 and absolute(rows[0]["exe"],root)==driver,rows
            assert "--backend=native" in rows[0]["argv"] and "--sdk-component=network" in rows[0]["argv"]
            actions.append({"step":label,"elapsedNs":time.monotonic_ns()-before,
                            "compile":int("-c" in rows[0]["argv"]),"link":int("--linker=cxclinker" in rows[0]["argv"])})
        obj=root/"stream.obj";dep=root/"stream.dependencies.json"
        app=root/"stream";facts=root/"stream.link.json"
        build("compile",[*base,"-std=c++26","-O0","-nostdinc","-nostdinc++","-I",support,
              f"--dependency-facts={dep}","-c",src,"-o",obj])
        elf_kind(obj,1)
        dependencies=json.loads(dep.read_text())
        assert dependencies["accepted"] and dependencies["complete"] and dependencies["safety"]=="ordinary-native"
        assert dependencies["objectBytes"]==obj.stat().st_size
        inputs={Path(x["path"]) for x in dependencies["inputs"]}
        assert src in inputs and support/"cx/net/native_loopback.hpp" in inputs
        assert any(x.name=="network.h" and x.is_relative_to(sdk/"sysroot") for x in inputs)
        build("link",[*base,"--linker=cxclinker","--link-facts",facts,obj,"-o",app])
        elf_kind(app,2)
        link=json.loads(facts.read_text())
        assert link["proof"]["accepted"] and link["proof"]["validatedInputs"] and link["proof"]["validatedImage"]
        assert link["proof"]["executableBytes"]==app.stat().st_size
        for path in (obj,dep,facts):shutil.copyfile(path,receipts/path.name)
        trace=receipts/"stream.trace"
        before=time.monotonic_ns()
        r=subprocess.run([a.strace,"-f","-s","512","-e",
            "trace=execve,socket,bind,getsockname,getpeername,listen,connect,accept,accept4,poll,ppoll,sendto,recvfrom,sendmsg,recvmsg,shutdown,close,getsockopt,fcntl,clock_gettime",
            "-o",str(trace),str(app)],cwd=root,env=env,capture_output=True,timeout=15)
        runtime=time.monotonic_ns()-before
        (receipts/"stream.stdout").write_bytes(r.stdout);(receipts/"stream.stderr").write_bytes(r.stderr)
        (receipts/"stream.exit").write_text(str(r.returncode))
        assert r.returncode==42 and r.stdout==r.stderr==b"",r
        raw=trace.read_text();rows=exec_receipts(raw)
        assert len(rows)==1 and absolute(rows[0]["exe"],root)==app,rows
        observation=observe(raw)
        result={"safety":"ordinary-native","actions":actions,"dependencies":dependencies,"link":link,
                "runtime":observation,"targetExit":r.returncode,"runtimeElapsedNs":runtime,
                "elapsedNs":time.monotonic_ns()-started}
        (receipts/"observation.json").write_text(json.dumps(result,indent=2))
        print(json.dumps(result))

if __name__=="__main__":main()
