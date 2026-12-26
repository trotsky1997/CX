#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native local loopback HTTP client/service; no external destination."""
import argparse,json,subprocess,tempfile,time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
source=Path(__file__).resolve().parent;fixture=source/"fixtures/s36-local-http";support=source.parent/"support"
sdk=cxc.parent.parent/"sysroot"
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk}","--sdk-component=network"]
observed={}
with tempfile.TemporaryDirectory(prefix="s36-local-http-") as tmp:
    root=Path(tmp)
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=60)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert q.returncode==expected,(label,q.returncode,q.stdout,q.stderr)
        return q
    src=root/"ordinary-http.cpp";src.write_bytes((fixture/src.name).read_bytes())
    obj=root/"ordinary-http.obj";exe=root/"ordinary-http.bin";facts=root/"ordinary-http.link.json"
    call("ordinary-http-compile",base+["-I",support,"-c",src,"-o",obj],0)
    assert obj.is_file() and obj.stat().st_size>0
    call("ordinary-http-link",base+["--linker=cxclinker",obj,"--link-facts",facts,"-o",exe],0)
    row=json.loads(facts.read_text());proof=row["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
    assert proof["executableBytes"]==exe.stat().st_size
    archive=Path(proof["sdkNetworkArchive"])
    assert archive.is_file() and archive.resolve().is_relative_to(sdk.resolve())
    assert proof["sdkNetworkMembersDecoded"]==1 and proof["sdkNetworkMembersSelected"]==1
    (out/facts.name).write_text(facts.read_text())
    call("ordinary-http-execute",[exe],42)
(out/"observations.json").write_text(json.dumps(observed,indent=2)+"\n")
print("S36_LOCAL_HTTP_CLI_PASS cases="+str(len(observed)))
