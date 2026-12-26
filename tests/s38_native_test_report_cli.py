#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native owned report unit and registry-to-JSON-lines integration."""
import argparse,json,subprocess,tempfile,time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
source=Path(__file__).resolve().parent;support=source.parent/"support"
sdk=cxc.parent.parent/"sysroot"
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk}"]
observed={}
with tempfile.TemporaryDirectory(prefix="s38-native-test-report-") as tmp:
    root=Path(tmp)
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=60)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert q.returncode==expected,(label,q.returncode,q.stdout,q.stderr)
        return q
    for name,origin in (("direct-report",source/"core_native_test_report.cpp"),
                        ("ordinary-report",source/"fixtures/s38-native-test-report/ordinary-report.cpp")):
        src=root/(name+".cpp");src.write_bytes(origin.read_bytes())
        obj=root/(name+".obj");exe=root/(name+".bin");facts=root/(name+".link.json")
        call(name+"-compile",base+["-I",support,"-c",src,"-o",obj],0)
        assert obj.is_file() and obj.stat().st_size>0
        call(name+"-link",base+["--linker=cxclinker",obj,"--link-facts",facts,"-o",exe],0)
        row=json.loads(facts.read_text());proof=row["proof"]
        assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
        assert proof["executableBytes"]==exe.stat().st_size
        (out/facts.name).write_text(facts.read_text())
        call(name+"-execute",[exe],42)
(out/"observations.json").write_text(json.dumps(observed,indent=2)+"\n")
print("S38_NATIVE_TEST_REPORT_CLI_PASS cases="+str(len(observed)))
