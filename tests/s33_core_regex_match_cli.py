#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual ordinary Native bounded regex matcher with internal physical linking."""
import argparse,json,subprocess,tempfile,time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
source=Path(__file__).resolve().parent;fixture=source/"fixtures/s33-regex-match";support=source.parent/"support"
sdk=cxc.parent.parent/"sysroot"
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk}"]
observed={}
with tempfile.TemporaryDirectory(prefix="s33-core-regex-") as tmp:
    root=Path(tmp)
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=60)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert q.returncode==expected,(label,q.returncode,q.stdout,q.stderr)
        return q
    src=root/"ordinary-match.cpp";src.write_bytes((fixture/src.name).read_bytes())
    obj=root/"ordinary-match.obj";exe=root/"ordinary-match.bin";facts=root/"ordinary-match.link.json"
    call("ordinary-match-compile",base+["-nostdinc","-nostdinc++","-I",support,"-c",src,"-o",obj],0)
    assert obj.is_file() and obj.stat().st_size>0
    call("ordinary-match-link",base+["--linker=cxclinker",obj,"--link-facts",facts,"-o",exe],0)
    row=json.loads(facts.read_text());proof=row["proof"]
    assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
    assert proof["executableBytes"]==exe.stat().st_size
    (out/facts.name).write_text(facts.read_text())
    call("ordinary-match-execute",[exe],42)
(out/"observations.json").write_text(json.dumps(observed,indent=2)+"\n")
print("S33_CORE_REGEX_MATCH_CLI_PASS cases="+str(len(observed)))
