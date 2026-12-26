#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual metadata-only CPS model parser/export/appendix gates."""
import argparse,json,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args(); cx=a.cx.resolve(strict=True);d=a.directory.resolve();d.mkdir(parents=True,exist_ok=True)
    obs={}
    with tempfile.TemporaryDirectory(dir=d,prefix="model-") as work:
        root=Path(work);folder=root/"lib/cps/Model";folder.mkdir(parents=True)
        source=folder/"Model.cps";add=folder/"Model@Debug.cps"
        doc={"name":"Model","cps_version":"0.15","cps_path":"@prefix@/lib/cps/Model","version":"2.1","compat_version":"2.0",
             "default_components":["api"],"platform":{"isa":"x86_64","kernel":"linux"},
             "configurations":["Debug","Release"],"requires":{},
             "components":{"api":{"type":"interface","includes":["@prefix@/include"],
             "configurations":{"Release":{"includes":None}}},
             "future":{"type":"future"}}}
        source.write_text(json.dumps(doc,separators=(",",":")))
        appendix={"name":"Model","configuration":"Debug","components":{"api":{"definitions":{"cpp":{"DEBUG":"1"}}}}}
        add.write_text(json.dumps(appendix,separators=(",",":")))
        def run(label,args,valid=True,error=None):
            start=time.monotonic_ns()
            r=subprocess.run([str(cx),"interop","cps",*map(str,args)],cwd=root,capture_output=True,timeout=40)
            dt=time.monotonic_ns()-start
            (d/(label+".stdout")).write_bytes(r.stdout); (d/(label+".stderr")).write_bytes(r.stderr)
            obs[label]={"rc":r.returncode,"elapsedNs":dt}
            if valid:
                assert r.returncode==0,(label,r.stdout,r.stderr)
                value=json.loads(r.stdout) if r.stdout else None;obs[label]["result"]=value;return value
            assert r.returncode!=0,(label,r.stdout,r.stderr)
            if error: assert error in (r.stderr+r.stdout).decode(errors="replace"),(label,r.stdout,r.stderr)
        result=run("actual-merged",["inspect","--from",source,"--json"])
        assert result["format"]=="cx.cps.package/1" and result["modelScope"]=="native-cps-model-v1"
        assert result["prefix"]==str(root) and result["components"]["api"]["configurations"]["Debug"]["definitions"]["cpp"]["DEBUG"]=="1"
        assert result["components"]["api"]["configurations"]["Release"]["includes"] is None
        actual=result["work"];assert actual["descriptorFiles"]==2 and actual["descriptorBytes"]==source.stat().st_size+add.stat().st_size
        assert (actual["components"],actual["ignoredComponents"],actual["configurations"],actual["directoryEntries"])==(2,1,2,2)
        assert "future" not in result["components"] and "future" in result["raw"]["components"]
        canonical=root/"model.json";canonical.write_text(json.dumps(result["raw"],separators=(",",":")))
        exported=root/"export"/"lib/cps/Model/Model.cps";exported.parent.mkdir(parents=True)
        run("canonical-export",["export","--from",canonical,"--out",exported,"--json"])
        assert json.loads(exported.read_text())==result["raw"]
        read=run("canonical-reparse",["inspect","--from",exported,"--json"])
        assert read["components"]==result["components"] and read["prefix"]==str(root/"export")
        invalid=root/"invalid.json"
        invalid.write_text('{"cps_version":"0.15","name":"Model","name":"Other"}')
        run("duplicate-key",["inspect","--from",invalid,"--json"],False,"duplicate JSON")
        invalid.write_text("["*65+"0"+"]"*65)
        run("depth-bound",["inspect","--from",invalid,"--json"],False,"depth budget")
        add.write_text(json.dumps({**appendix,"name":"Other"}))
        run("appendix-identity",["inspect","--from",source,"--json"],False,"appendix")
        add.write_text(json.dumps(appendix,separators=(",",":")))
        restored=run("restored",["inspect","--from",source,"--json"])
        assert restored==result
    (d/"observations.json").write_text(json.dumps(obs,indent=2)+"\n")
    print("CPS S28 MODEL CLI PASS cases="+str(len(obs)))
if __name__=="__main__":main()
