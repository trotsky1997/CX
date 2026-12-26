#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical command graph, leaf and group discovery; no old binary."""
import argparse, json, subprocess, tempfile, time
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    args=p.parse_args()
    cx=args.cx.resolve(strict=True)
    invocations=[]
    with tempfile.TemporaryDirectory(dir=args.work) as cwd:
        def call(*tokens,status=0):
            before=time.monotonic_ns()
            r=subprocess.run([cx,*tokens],cwd=cwd,capture_output=True,text=True,timeout=60)
            invocations.append({"args":tokens,"exitCode":r.returncode,"elapsedNs":time.monotonic_ns()-before})
            assert r.returncode==status,(tokens,r.returncode,r.stdout,r.stderr)
            return r
        catalog=json.loads(call("--help","--json").stdout)
        assert catalog==json.loads(call("help","--format=json-v2").stdout)
        assert catalog["format"]=="cx-cli/2" and catalog["schema"]==2
        paths={tuple(row["path"]):row for row in catalog["commands"]}
        assert len(paths)==len(catalog["commands"]) and len(paths)>=70
        def measure(doc,expected):
            counts=doc["work"]
            assert counts=={"registeredCommands":len(expected),"returnedCommands":len(expected),
                            "declaredFields":sum(len(c["options"]) for c in expected)},doc
            assert doc["commands"]==expected
        measure(catalog,catalog["commands"])
        for path,row in paths.items():
            assert path and row["category"]==(path[0] if len(path)==2 else "root")
            assert "aliases" not in row and "legacyHandler" not in row,row
            fields=[name for field in row["options"] for name in field["names"]]
            assert len(fields)==len(set(fields)) and "--help" in fields, (path,fields)
            leaf=json.loads(call(*path,"--json","--help").stdout)
            measure(leaf,[row])
            human=call("help",*path).stdout
            assert "\ncx "+" ".join(path)+" [OPTIONS]" in human,(path,human)
        groups={path[0] for path in paths if len(path)==2}
        for group in groups:
            group_doc=json.loads(call(group,"--help","--json").stdout)
            measure(group_doc,[row for path,row in paths.items() if len(path)==2 and path[0]==group])
            assert "Legacy" not in call("help",group).stdout
        assert ("pkg","info") in paths and ("show",) not in paths and ("info",) not in paths
        assert all(("toolchain",operation) in paths for operation in ("show","list","verify","install"))
        assert not any(field["positional"] for field in paths[("toolchain","show")]["options"])
        assert paths[("ide","lsp")]["output"]["dedicatedStream"]
        assert call("help","--all").stdout.find("LEGACY COMMAND REFERENCE")==-1
        assert not list(Path(cwd).iterdir())
        print(json.dumps({"commands":len(paths),"groups":len(groups),"work":catalog["work"],
                          "invocations":invocations,"allDiscoveryPassed":True}))
if __name__=="__main__": main()
