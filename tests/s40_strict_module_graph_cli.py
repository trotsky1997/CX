#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Real CXC scans; valid import graph cannot become Strict body proof.
import argparse,json,os,shutil,subprocess,tempfile,time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cx",type=Path,required=True)
p.add_argument("--cxc",type=Path,required=True)
p.add_argument("--receipts",type=Path,required=True)
p.add_argument("--strace",default="strace")
a=p.parse_args()
cx=a.cx.resolve(); cxc=a.cxc.resolve(); receipts=a.receipts.resolve()
receipts.mkdir(parents=True,exist_ok=True)
fixture=Path(__file__).resolve().parent/"fixtures/s25-native-module-batch"
with tempfile.TemporaryDirectory(prefix="s40-module-graph-") as d:
    root=Path(d);shutil.copytree(fixture,root,dirs_exist_ok=True)
    env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
    source=root/"app/main.cpp"; original=source.read_text()
    results=[]
    for name,text,expected in (
      ("complete",original,"imported body safety is not proved"),
      ("unknown",original.replace("import sample_beta;","import unknown_beta;",1),"imports unobserved module unknown_beta"),
      ("restore",original,"imported body safety is not proved"),
    ):
        source.write_text(text)
        trace=receipts/(name+".trace")
        start=time.monotonic_ns()
        run=subprocess.run([a.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),
                            str(cx),"--json","build","-p","app","--offline"],cwd=root,env=env,
                           capture_output=True,text=True,timeout=120)
        elapsed=time.monotonic_ns()-start
        (receipts/(name+".stdout")).write_text(run.stdout);(receipts/(name+".stderr")).write_text(run.stderr)
        assert run.returncode==1,(name,run)
        data=json.loads(run.stdout);data=data.get("data",data)
        assert expected in json.dumps(data),(name,data)
        graph=data["safety"]["nativeModuleGraph"]
        assert graph["accepted"] is False and graph["bodySafety"]=="unproved"
        assert graph["plannedUnits"]==graph["scannedUnits"]==graph["scanAttempts"]==3
        assert graph["graphValidated"]==(name!="unknown")
        if graph["graphValidated"]:
            assert graph["providers"]==graph["dependencyEdges"]==2 and graph["topologicallyOrderedUnits"]==3
        lines=trace.read_text()
        scans=[line for line in lines.splitlines() if 'execve("' + str(cxc) + '"' in line and '"-fdeps-format=p1689r5"' in line]
        assert len(scans)==3 and all('"--backend=native"' in line and '"-E"' in line for line in scans)
        assert not any('"--linker=cxclinker"' in line or '"-c"' in line for line in lines.splitlines() if "execve(" in line)
        assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in lines.splitlines())
        assert not any(root.rglob("*.obj")) and not any(root.rglob("*.bmi"))
        results.append({"name":name,"exitCode":run.returncode,"elapsedNs":elapsed,"actualScans":len(scans),"graph":graph})
    (receipts/"observations.json").write_text(json.dumps(results,indent=2))
    print("S40_STRICT_MODULE_GRAPH_CLI_PASS cases=3 scans=9 bodySafety=unproved")
