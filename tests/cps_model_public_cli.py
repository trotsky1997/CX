#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser();p.add_argument("--cx",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--strace",default="strace");a=p.parse_args();cx=a.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s28-cps-model-",dir=a.work) as td:
        root=Path(td);logs=root/"logs";logs.mkdir();observations=[]
        ambient=root/"ambient";ghost=ambient/"Ghost"/"Ghost.cps";ghost.parent.mkdir(parents=True)
        ghost.write_text(json.dumps({"name":"Ghost","cps_version":"0.15","version":"1.0.0","cps_path":"@prefix@/Ghost","default_components":["headers"],"components":{"headers":{"type":"interface"}}}))
        description={"name":"Widget","cps_version":"0.15","version":"2.0.0","compat_version":"1.0.0",
            "cps_path":"@prefix@/lib/cps/Widget","default_components":["core"],"configurations":["Debug","Release"],
            "platform":{"isa":"x86_64","kernel":"linux"},"requires":{"Ghost":{"version":"1.0.0"}},
            "components":{"core":{"type":"interface","includes":{"cpp":["@prefix@/include"]},
                "configurations":{"Debug":{"definitions":{"cpp":{"MODE":"11"}},"x_vendor":{"opaque":1}},
                                  "Release":{"definitions":{"cpp":{"MODE":"22"}}}}},
                          "other":{"type":"interface","requires":["Ghost:headers"]},
                          "Future":{"type":"future-kind","vendor":{"keep":True}}},
            "x_owner":{"metadata":"model-only"}}
        desc=root/"description.json";desc.write_text(json.dumps(description))
        def call(*args,status=0):
            trace=logs/str(len(observations));before=time.monotonic_ns()
            env={**os.environ,"NO_COLOR":"1","CPS_PATH":str(ambient),"CPS_PREFIX_PATH":str(ambient)}
            r=subprocess.run([a.strace,"-f","-e","trace=execve,openat,newfstatat","-s","8192","-o",str(trace),
                str(cx),"interop","cps",*map(str,args),"--json"],cwd=root,env=env,capture_output=True,text=True,timeout=60)
            raw=trace.read_text().splitlines()
            rows=[l for l in raw if "execve(" in l and re.search(r"= 0$",l)]
            assert r.returncode==status,(args,r.returncode,r.stdout,r.stderr)
            report=json.loads(r.stdout)
            assert len(rows)==1 and f'execve("{cx}"' in rows[0],rows
            assert not any(str(ambient) in l and "execve(" not in l for l in raw),raw
            observations.append({"args":list(map(str,args)),"exitCode":r.returncode,"elapsedNs":time.monotonic_ns()-before,
                "exec":rows,"descriptorAccess":[l for l in raw if ".cps" in l and "execve(" not in l]})
            return report
        caps=call("capabilities");assert caps["modelScope"]=="native-cps-model-v1" and caps["installation"] and not caps["execution"]
        assert caps["nativeInstallation"]["scope"]=="native-cps-installed-v1"
        prefix=root/"prefix";out=prefix/"lib/cps/Widget/Widget.cps";out.parent.mkdir(parents=True)
        exported=call("export","--from",desc,"--out",out);first=out.read_bytes();assert json.loads(first)==exported
        repeated=call("export","--from",desc,"--out",out);assert repeated==exported and out.read_bytes()==first
        relocated=root/"relocated/lib/cps/Widget";relocated.parent.mkdir(parents=True)
        split=call("export-split","--from",desc,"--out",relocated);assert set(split["files"])=={"Widget.cps","Widget@Debug.cps","Widget@Release.cps"}
        for name,doc in split["files"].items():assert json.loads((relocated/name).read_text())==doc
        inspected=call("inspect","--from",relocated/"Widget.cps","--out",root/"model.json")
        assert inspected["raw"]["components"]["core"]["configurations"]["Debug"]["x_vendor"]=={"opaque":1}
        assert inspected["raw"]["components"]["Future"]==description["components"]["Future"] and "Future" not in inspected["components"]
        assert inspected["prefix"]==str(root/"relocated") and inspected["work"]["descriptorFiles"]==3
        assert inspected["metadataOnly"] and not inspected["consumptionAllowed"] and not inspected["materialized"]
        imported=call("import","--from",relocated/"Widget.cps","--component","core","--configuration","Release")
        assert imported["component"]["configuration"]=="Release" and "MODE=22" in imported["usage"]["definitions"]
        assert imported["provenance"]["material"]["available"] is False and not imported["consumptionAllowed"]
        resolved=call("resolve","--name","Widget","--prefix",root/"relocated","--target","linux-x64","--component","core","--configuration","Debug")
        assert resolved["selected"][0]["package"]=="Widget" and resolved["selected"][0]["configuration"]=="Debug"
        assert "MODE=11" in resolved["usage"]["definitions"] and "MODE=22" not in resolved["usage"]["definitions"]
        assert resolved["usage"]["includes"]==[str(root/"relocated/include")] and "native" not in resolved
        assert resolved["modelInputWork"]["descriptorFiles"]==3 and resolved["searchWork"]["candidates"]==1
        assert resolved["target"]=={"isa":"x86_64","kernel":"linux"} and not resolved["consumptionAllowed"]
        missing=call("resolve","--from",relocated/"Widget.cps","--component","other","--target","linux-x64",status=1)
        assert missing["error"]["code"]=="cps-missing-package"
        explicit_empty=root/"empty";explicit_empty.mkdir()
        refused=call("resolve","--name","Ghost","--prefix",explicit_empty,status=1)
        assert refused["error"]["code"] in ("cps-package","cps-missing-package")
        malformed=root/"bad.json";malformed.write_text('{"name":"Widget","name":"Different"}')
        invalid=call("export","--from",malformed,"--out",out,status=1)
        assert invalid["error"]["code"] and out.read_bytes()==first
        wrong=root/"Wrong.cps";bad_output=call("export","--from",desc,"--out",wrong,status=1)
        assert bad_output["error"]["code"]=="cps-output" and not wrong.exists()
        print(json.dumps({"capabilities":caps,"export":exported,"split":split,"inspect":inspected,
            "import":imported,"resolve":resolved,"observations":observations}))
if __name__=="__main__":main()
