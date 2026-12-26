#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual Native CPS consumer boundary and no stale execution."""
import argparse,importlib.util,json,os,subprocess,tempfile,time
from pathlib import Path

p=argparse.ArgumentParser()
p.add_argument("--cx",required=True,type=Path);p.add_argument("--cxc",required=True,type=Path)
p.add_argument("--archive-builder",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cx=a.cx.resolve();cxc=a.cxc.resolve();receipts=a.receipts.resolve();receipts.mkdir(parents=True,exist_ok=True)
spec=importlib.util.spec_from_file_location("native_archive_builder",a.archive_builder.resolve())
builder=importlib.util.module_from_spec(spec);spec.loader.exec_module(builder)
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1"}
results={}
with tempfile.TemporaryDirectory(prefix="cx-s29-consumer-boundary-") as tmp:
    root=Path(tmp).resolve();origin=root/"origin";installed=root/"installed";project=root/"consumer";project.mkdir()
    rel=Path("lib/cps/Bounded/Bounded.cps");descriptor=origin/rel;descriptor.parent.mkdir(parents=True)
    header=origin/"include/bounded.hpp";header.parent.mkdir();header.write_text('extern "C" int bounded_answer();\n')
    archive=origin/"lib/libbounded.a";src=root/"provider.cpp";obj=root/"provider.obj"
    src.write_text('extern "C" int bounded_answer(){return 42;}\n')
    def call(name,argv,cwd,expected=0,needle=None):
        started=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=cwd,env=env,capture_output=True,text=True,timeout=60)
        results[name]={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-started,"stdout":q.stdout,"stderr":q.stderr}
        (receipts/(name+".json")).write_text(json.dumps(results[name],indent=2)+"\n")
        assert q.returncode==expected,(name,q.returncode,q.stdout,q.stderr)
        if needle:assert needle.lower() in (q.stdout+q.stderr).lower(),(name,q.stdout,q.stderr)
        return q
    call("real-provider",[cxc,"--backend=native","--compile-device=cpu","--target=linux","-std=c++23",
                          "-nostdinc","-nostdinc++",f"--sysroot={cxc.parent.parent / 'sysroot'}","-c",src,"-o",obj],root)
    archive.write_bytes(builder.archive_bytes([("provider.obj",obj.read_bytes())]))
    descriptor.write_text(json.dumps({"name":"Bounded","cps_version":"0.15","version":"1.0.0",
        "cps_path":"@prefix@/lib/cps/Bounded","platform":{"isa":"x86_64","kernel":"linux"},
        "default_components":["api"],"configurations":["Release"],"components":{"api":{"type":"archive",
        "location":"@prefix@/lib/libbounded.a","includes":["@prefix@/include"],
        "file_sets":[{"type":"includes","root":"@prefix@/include","files":["bounded.hpp"]}]}}})+"\n")
    call("actual-install",[cx,"--json","interop","cps","install","--from",descriptor,"--prefix",installed,
                           "--target","linux-x64","--component","api","--configuration","Release"],root)
    manifest=project/"cx.toml"
    manifest.write_text('[package]\nname="consumer"\nversion="1.0.0"\ncpp=23\n[dependencies]\n'
        'bounded={cps="Bounded",descriptor="../installed/lib/cps/Bounded/Bounded.cps",components=["api"],configuration="Release"}\n'
        '[native]\nkind="app"\nmodules=false\nsources=["main.cpp"]\n')
    main=project/"main.cpp";good='#include <bounded.hpp>\nint main(){return bounded_answer();}\n';main.write_text(good)
    lock=[cx,"--json","lock","--offline"];call("lock",lock,project)
    run=[cx,"--json","run","--mode","ordinary-native","--offline","--locked"]
    def success(name):
        q=call(name,run,project,42);data=json.loads(q.stdout);data=data.get("data",data)
        assert data["exitCode"]==42 and data["nativePackageMode"]=="ordinary-native"
        proof,=data["nativeCps"];assert proof["scope"]=="native-cps-installed-v1" and proof["bodySafety"]=="unproved"
        assert proof["archives"]==[str(installed/"lib/libbounded.a")]
        assert proof["headers"]==[str(installed/"include/bounded.hpp")]
        assert data["units"][0]["dependencyFacts"]["safety"]=="ordinary-native"
        return Path(data["executable"])
    first=success("cold-actual-consumer");first_bytes=first.read_bytes()
    assert success("warm-current-consumer")==first
    generation=project/".cx/native-dag"
    prior={x.name for x in generation.iterdir()}
    lock_bytes=(project/"cx.lock").read_bytes()
    def refused(name,needle,argv=run):
        q=call(name,argv,project,1,needle);data=json.loads(q.stdout);data=data.get("data",data)
        assert "executable" not in data and "outputs" not in data
        assert {x.name for x in generation.iterdir()}==prior and first.read_bytes()==first_bytes
        assert (project/"cx.lock").read_bytes()==lock_bytes
    refused("default-strict-unproved","unproved",[cx,"--json","run","--offline","--locked"])
    installed_header=installed/"include/bounded.hpp";saved=installed_header.read_bytes()
    installed_header.unlink();refused("missing-selected-header","installed")
    installed_header.symlink_to(header);refused("linked-selected-header","installed");installed_header.unlink()
    installed_header.write_bytes(saved)
    receipt=installed/".cx-cps-install.json";old=receipt.read_bytes();doc=json.loads(old);doc["target"]="linux-arm64"
    receipt.write_text(json.dumps(doc));refused("wrong-installed-receipt-target","receipt");receipt.write_bytes(old)
    installed_archive=installed/"lib/libbounded.a";old_archive=installed_archive.read_bytes()
    installed_archive.write_bytes(b"!"*len(old_archive));refused("bad-actual-archive","archive");installed_archive.write_bytes(old_archive)
    extra=installed/"include/undeclared.hpp";extra.write_text('int ignored();\n')
    main.write_text('#include <bounded.hpp>\n#include <undeclared.hpp>\nint main(){return bounded_answer();}\n')
    refused("actual-unselected-header-consumed","undeclared CPS header")
    main.write_text(good);extra.unlink()
    success("restored-current-consumer")
(receipts/"observations.json").write_text(json.dumps(results,indent=2)+"\n")
print("CPS_S29_NATIVE_CONSUMER_BOUNDARY_CLI_PASS cases="+str(len(results)))
