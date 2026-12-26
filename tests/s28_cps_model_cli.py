#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real CPS parse/selection/export metadata-model qualification."""
import argparse
import copy
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s28_cps_model_observe import model_trace,inspect_observation,widget_resolution,model_work


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx=args.cx.resolve()
    fixture=Path(__file__).resolve().parent/"fixtures/s28-cps-model"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts:receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s28-cps-model-",dir=args.work) as tmp:
        root=Path(tmp).resolve()
        shutil.copytree(fixture,root,dirs_exist_ok=True)
        widget=root/"widget/lib/cps/Widget/Widget.cps"
        atlas_x64=root/"atlas-x64/lib/cps/Atlas/Atlas.cps"
        atlas_arm=root/"atlas-arm/lib/cps/Atlas/Atlas.cps"
        future=root/"future/lib/cps/Future/Future.cps"
        leaf=root/"leaf/lib/cps/Leaf/Leaf.cps"
        platform_arm=root/"platform-arm.json"
        # Deliberately set ambient paths to a real matching descriptor. The
        # explicit local-only route must not search them implicitly.
        env={**os.environ,"NO_COLOR":"1","LC_ALL":"C",
             "CPS_PATH":str(atlas_x64.parent),"CPS_PREFIX_PATH":str(atlas_x64.parents[3])}
        steps=[]
        started=time.monotonic()

        def call(label,operation,options=(),accepted=True,legacy=False):
            trace=root/(label+".exec")
            route=["cps"] if legacy else ["interop","cps"]
            argv=[str(cx),"--json",*route,operation,*map(str,options)]
            before=time.monotonic()
            result=subprocess.run([args.strace,"-f","-yy","-e","trace=execve,open,openat,openat2,connect",
                                   "-s","16384","-o",str(trace),*argv],cwd=root,env=env,text=True,
                                  capture_output=True,timeout=120)
            raw=trace.read_text()
            if receipts:
                for ext,value in (("exec",raw),("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+ext)).write_text(value)
            assert (result.returncode==0 if accepted else result.returncode!=0),(label,result)
            opened=model_trace(raw,cx,root)
            assert not any(file.suffix in (".a",".so",".o",".obj",".lib",".dll",".bmi")
                           for file in root.rglob("*") if file.is_file())
            steps.append({"step":label,"elapsedSeconds":time.monotonic()-before,
                          "cxInvocations":1,"compilerInvocations":0,"nativeLinks":0,
                          "targetRuns":0,"actualLocalOpens":opened})
            doc=json.loads(result.stdout)
            return doc.get("data",doc)

        inspected={}
        for name,file,ignored in (("widget",widget,0),("atlas-x64",atlas_x64,0),("atlas-arm",atlas_arm,0),
                                  ("future",future,1),("leaf",leaf,0)):
            report=call(name+"-inspect","inspect",["--from",file])
            inspected[name]=inspect_observation(report,file,ignored)
            if file==future:
                assert set(report["components"])=={"known"} and "unsupported" in report["raw"]["components"]

        import_report=call("engine-import","import",["--from",widget,"--component","engine","--configuration","Release"])
        assert import_report["schema"]=="cx-package/1" and import_report["provider"]=="cps"
        assert import_report["name"]=="Widget" and import_report["version"]=="2.3.1"
        assert import_report["provenance"]["material"]=={"available":False,"kind":"metadata-only"}
        assert import_report["metadata"]["requirements"]=={"Atlas":{"version":"1.2.0","components":["headers"]}}
        assert import_report["component"]["name"]=="engine" and import_report["component"]["configuration"]=="Release"
        assert import_report["component"]["attributes"]["location"]=="@prefix@/lib/libwidget.a"
        assert import_report["usage"]["link_libraries"]==[str(widget.parents[3]/"lib/libwidget.a")]
        model_work(import_report["work"])

        # Explicit local candidate order: first incompatible ISA is skipped
        # without touching any artifact. Select the compatible local variant.
        def resolve_widget(label,descriptor,configuration,arch,**kwargs):
            if arch=="x64":
                selected,other=atlas_x64,atlas_arm
                target=["--target","linux-x64"]
            else:
                selected,other=atlas_arm,atlas_x64
                target=["--platform",platform_arm]
            options=["--from",descriptor,"--package-file",other,"--package-file",selected,
                     "--configuration",configuration,"--language","cpp",*target]
            if kwargs.get("exact"):options.extend(["--version","2.3.1","--exact"])
            if kwargs.get("compatible"):options.extend(["--version","2.1.0"])
            report=call(label,"resolve",options)
            work=widget_resolution(report,descriptor,selected,configuration)
            assert report["target"]["isa"]==("x86_64" if arch=="x64" else "aarch64")
            assert report["target"]["kernel"]=="linux"
            inputs=report["modelInputs"]
            assert len(inputs)==3
            assert {Path(row["descriptor"]) for row in inputs}=={descriptor,selected,other}
            assert all(model_work(row["work"])["descriptorFiles"]==1 and
                       row["work"]["descriptorBytes"]==Path(row["descriptor"]).stat().st_size for row in inputs)
            return report

        selections={"debug-x64":resolve_widget("debug-x64",widget,"Debug","x64",exact=True),
                    "release-x64":resolve_widget("release-x64",widget,"Release","x64",compatible=True),
                    "release-arm-model":resolve_widget("release-arm-model",widget,"Release","arm")}
        leaf_result=call("symbolic-leaf","resolve",["--from",leaf,"--target","linux-x64"])
        assert leaf_result["metadataOnly"] is True and leaf_result["consumptionAllowed"] is False
        assert {r["name"] for r in leaf_result["selected"]}=={"Leaf:feature","Leaf:headers"}
        assert leaf_result["usage"]["includes"]==[str(leaf.parents[3]/"include/leaf")]
        assert leaf_result["usage"]["definitions"]==["LEAF=1"]
        assert leaf_result["usage"]["link_libraries"]==[]
        named=call("explicit-prefix","resolve",["--name","Atlas","--prefix",atlas_x64.parents[3],"--target","linux-x64","--configuration","Debug"])
        assert len(named["selected"])==1 and named["selected"][0]["descriptor"]==str(atlas_x64)
        assert named["selected"][0]["version"]=="1.4.0" and named["metadataOnly"] is True
        model_work(named["work"])

        # Canonical export is the real CPS JSON returned and written by CX.
        # Move descriptor coordinate only; no material is fabricated.
        exported=root/"relocated/lib/cps/Widget/Widget.cps"
        exported.parent.mkdir(parents=True)
        doc=call("export","export",["--from",widget,"--out",exported])
        assert doc==json.loads(exported.read_text())==json.loads(widget.read_text())
        good_export=exported.read_bytes()
        reread=call("reparse-export","inspect",["--from",exported])
        inspect_observation(reread,exported)
        selections["relocated"]=resolve_widget("resolve-export",exported,"Release","x64")
        assert selections["relocated"]["usage"]["link_libraries"]!=selections["release-x64"]["usage"]["link_libraries"]

        failures={};restored={}
        source_bytes=widget.read_bytes()
        source_model=json.loads(source_bytes)
        def reject(label,operation,options,code,reason,legacy=False):
            doc=call(label,operation,options,False,legacy)
            assert doc.get("ok") is not True and "selected" not in doc and "usage" not in doc,doc
            assert doc["error"]["code"]==code and reason in doc["error"]["message"],doc
            failures[label]=doc
            assert exported.read_bytes()==good_export
        reject("ambient-dependency","resolve",["--from",widget,"--target","linux-x64"],"cps-missing-package","Atlas")
        reject("missing-component","resolve",["--from",widget,"--package-file",atlas_x64,"--component","no-such","--target","linux-x64"],"component-not-found","no-such")
        reject("unknown-ignored-component","resolve",["--from",future,"--component","unsupported","--target","linux-x64"],"component-not-found","unsupported")
        reject("missing-configuration","resolve",["--from",widget,"--package-file",atlas_x64,"--configuration","Unknown","--target","linux-x64"],"configuration-not-found","Unknown")
        reject("version-outside","resolve",["--from",widget,"--package-file",atlas_x64,"--version","1.9.0","--target","linux-x64"],"cps-missing-package","Widget")
        reject("target-no-compatible","resolve",["--from",widget,"--package-file",atlas_arm,"--target","linux-x64"],"cps-missing-package","Atlas")

        for label,mutate,operation,code,reason in (
            ("unsupported-schema",lambda d:d.update(cps_version="0.14"),"inspect","unsupported_schema","exactly schema 0.15"),
            ("invalid-unselected",lambda d:d["components"]["extra"].update(definitions={"cpp":{"BAD":42}}),"inspect","invalid_component","extra"),
            ("unsafe-path",lambda d:d["components"]["extra"].update(includes={"cpp":["@prefix@/../outside"]}),"export","invalid_component","extra"),
            ("bad-requirement",lambda d:d["requires"]["Atlas"].update(version=7),"inspect","invalid_package","Atlas"),
            ("dependency-cycle",lambda d:d["components"]["engine"]["requires"].append(":client@@"),"resolve","cps-cycle","Widget:client@Debug"),
        ):
            invalid=copy.deepcopy(source_model);mutate(invalid)
            widget.write_text(json.dumps(invalid,indent=2)+"\n")
            if operation=="export":options=["--from",widget,"--out",exported]
            elif operation=="resolve":options=["--from",widget,"--package-file",atlas_x64,"--target","linux-x64","--configuration","Debug"]
            else:options=["--from",widget]
            reject(label,operation,options,code,reason)
            widget.write_bytes(source_bytes)
            restored[label]=resolve_widget(label+"-restored",widget,"Debug","x64")
        # Duplicate semantic keys must not silently overwrite a prior field.
        widget.write_bytes(source_bytes.replace(b'"name": "Widget"',b'"name": "Widget", "name": "Other"',1))
        reject("duplicate-key","inspect",["--from",widget],"invalid_package","duplicate")
        widget.write_bytes(source_bytes)
        restored["duplicate-key"]=resolve_widget("duplicate-key-restored",widget,"Debug","x64")
        # Retired flat route must not dispatch to the current model.
        reject("retired-flat","inspect",["--from",widget],"arguments","unknown command",True)
        assert widget.read_bytes()==source_bytes and exported.read_bytes()==good_export

        output={"inspected":inspected,"import":import_report,"selections":selections,"leaf":leaf_result,
                "explicitPrefix":named,"refusals":failures,"restored":restored,
                "elapsedSeconds":time.monotonic()-started,"observedWork":{"steps":steps,
                 **{key:sum(row[key] for row in steps) for key in ("cxInvocations","compilerInvocations","nativeLinks","targetRuns")}}}
        if receipts:(receipts/"observation.json").write_text(json.dumps(output,indent=2))
        print(json.dumps(output,ensure_ascii=False))


if __name__=="__main__":main()
