#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual distinct Native provider/BMI batch and ordinary importer workspace."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import safety_report,policy_ok,absolute
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import actual_sdk_report,sdk_link_proof
from s25_native_module_batch_observe import MODULES,provider_identity,importer_identity,import_receipt,parse_request,batch_observation
from s25_native_module_batch_trace import batch_trace


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx,cxc=args.cx.resolve(),args.cxc.resolve()
    fixture=Path(__file__).resolve().parent/"fixtures/s25-native-module-batch"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts: receipts.mkdir(parents=True,exist_ok=True)
    if args.work: args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s25-native-module-batch-",dir=args.work) as tmp:
        root=Path(tmp).resolve()
        shutil.copytree(fixture,root,dirs_exist_ok=True)
        env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
        actions=[]
        started=time.monotonic()

        def invoke(label,command,expected,batch,linked,executed,ordinary=True):
            begin=time.monotonic()
            trace=root/(label+".exec")
            argv=[str(cx),"--json",command,"-p","app","--offline"]
            if ordinary: argv.extend(["--mode","ordinary-module"])
            result=subprocess.run([args.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),*argv],
                                  cwd=root,env=env,text=True,capture_output=True,timeout=180)
            raw=trace.read_text()
            if receipts:
                for ext,value in (("exec",raw),("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+ext)).write_text(value)
            assert (result.returncode==expected if expected is not None else result.returncode!=0),(label,result)
            observed=batch_trace(raw,cx,cxc,root,batch,linked,executed)
            actions.append({"step":label,"elapsedSeconds":time.monotonic()-begin,"batchInvocations":len(observed["batches"]),
                            "nativeLinks":len(observed["links"]),"targetRuns":len(observed["apps"]),"driverQueries":observed["queries"]})
            doc=json.loads(result.stdout)
            return doc.get("data",doc),observed

        def successful(label,command):
            report,trace=invoke(label,command,42 if command=="run" else 0,True,True,command=="run")
            if command=="run":
                assert report["format"]=="cx-process/1" and report["exitCode"]==42
                build=report["build"]
            else:
                assert report["status"]=="linked"
                build=report
            assert build["compiled"]==3 and build["cached"]==0
            assert report["moduleImportMode"]=="ordinary-native"
            graph=report["packageActionGraph"]
            assert graph["status"]=="resolved" and graph["roots"]==["product/app"]
            assert {row["id"]:set(row["needs"]) for row in graph["actions"]}=={
                "product/alpha":set(),"product/beta":set(),"product/app":{"product/alpha","product/beta"}}
            outputs=report["outputs"]
            assert set(outputs)=={"app","importerObject","providerObjects","providerBmis","request","batchFacts"}
            assert set(outputs["providerObjects"])==set(outputs["providerBmis"])==MODULES.keys()
            request=absolute(outputs["request"],root)
            batch_file=absolute(outputs["batchFacts"],root)
            importer=absolute(outputs["importerObject"],root)
            app=absolute(outputs["app"],root)
            generation=app.parent
            assert generation.is_relative_to(root) and generation==request.parent==batch_file.parent==importer.parent
            assert request.is_file() and batch_file.is_file() and importer.is_file() and app.is_file()
            staged_request=trace["batches"][0]["request"]
            staged_batch=trace["batches"][0]["facts"]
            stage=staged_request.parent
            assert stage==staged_batch.parent and stage.parent==generation.parent and stage!=generation
            assert not stage.exists()
            assert staged_request.name==request.name and staged_batch.name==batch_file.name
            rows=parse_request(request.read_text())
            provider_rows={r["module"]:r for r in rows if r["kind"]=="provider"}
            importer_row=rows[-1]
            assert importer_row["source"]==str(root/"app/main.cpp")
            assert set(trace["links"][0]["inputs"])=={Path(row["object"]) for row in rows}
            assert len(trace["links"][0]["inputs"])==3
            assert Path(trace["links"][0]["output"]).parent==stage
            if command=="run": assert trace["apps"]==[app]
            provider_reports={row["module"]:row for row in report["nativeModuleProviders"]}
            assert set(provider_reports)==MODULES.keys() and len(report["nativeModuleProviders"])==2
            assert len(report["units"])==3 and [u["kind"] for u in report["units"]]==["provider","provider","importer"]
            provider_units={u["module"]:u for u in report["units"][:-1]}
            providers={}
            products=[request,batch_file,importer,app]
            for module,row in provider_rows.items():
                source=root/MODULES[module][0]/"provider.cppm"
                obj=absolute(outputs["providerObjects"][module],root)
                bmi=absolute(outputs["providerBmis"][module],root)
                assert obj.parent==bmi.parent==generation
                assert obj.name==Path(row["object"]).name and bmi.name==Path(row["bmi"]).name
                assert Path(row["object"]).parent==Path(row["bmi"]).parent==stage
                assert row["source"]==str(source)
                observation=provider_identity(module,source,obj,bmi)
                fact=generation/Path(row["facts"]).name
                safety=generation/Path(row["safetyReport"]).name
                assert fact.is_file() and safety.is_file()
                raw=json.loads(fact.read_text())
                assert raw==provider_reports[module]
                assert raw["schema"]=="cxc.native-module-provider.v1" and raw["scope"]=="native-module-provider-v1"
                assert raw["accepted"] is True and raw["validatedBmi"] is True and raw["validatedObject"] is True
                assert all(raw[k]==v for k,v in observation["bmi"].items())
                assert raw["objectBytes"]==observation["objectBytes"] and raw["bmiWriteRecords"]==1
                assert all(raw[k]==row[k] for k in ("source","object","bmi"))
                policy,summary,diagnostics=safety_report(safety)
                assert policy_ok(policy,summary) and not diagnostics and summary["objectBytes"]==obj.stat().st_size
                unit=provider_units[module]
                assert unit["package"]==MODULES[module][0] and unit["source"]==str(source)
                assert all(absolute(unit[k],root)==v for k,v in
                           (("object",obj),("bmi",bmi),("facts",fact),("safetyReport",safety)))
                assert unit["nativeSafety"]=={"policy":policy,"summary":summary}
                providers[module]={"object":obj,"bmi":bmi,"stagedBmi":Path(row["bmi"]),
                                   "observation":observation}
                products.extend((obj,bmi,fact,safety))
            assert importer.name==Path(importer_row["object"]).name
            importer_facts=generation/Path(importer_row["facts"]).name
            raw_import=json.loads(importer_facts.read_text())
            assert raw_import==report["nativeModuleImport"]
            import_receipt(raw_import,root/"app/main.cpp",importer,providers,Path(importer_row["object"]))
            unit=report["units"][-1]
            assert unit["package"]=="app" and unit["source"]==str(root/"app/main.cpp")
            assert absolute(unit["object"],root)==importer and absolute(unit["facts"],root)==importer_facts
            assert unit["mode"]=="ordinary-native" and unit["nativeModuleImport"]==raw_import and "nativeSafety" not in unit
            assert not Path(str(importer)+".native-safety.jsonl").exists()
            products.append(importer_facts)
            raw_batch=json.loads(batch_file.read_text())
            assert raw_batch==report["nativeModuleBatch"]
            batch_observation(raw_batch,rows,providers,importer)
            identities=importer_identity(importer,providers)
            actual_sdk_report(report["compiler"]["nativeSdk"],cxc.parent.parent,cxc)
            link=build["linkDetails"]["app"]["nativeLink"]
            image=accepted_link_facts(link,app.read_bytes(),1,0)
            sdk_link_proof(link,cxc.parent.parent,0)
            assert len(products)==len(set(products))
            if receipts:
                for product in products: shutil.copyfile(product,receipts/(label+"-"+product.name))
            return {"batch":raw_batch,"providers":{k:v["observation"] for k,v in providers.items()},
                    "importer":raw_import,"calls":identities,"image":image},products

        good,previous=successful("batch-build","build")
        ran,previous=successful("batch-run","run")
        parent=previous[0].parent.parent
        app_src=root/"app/main.cpp"
        alpha_src=root/"alpha/provider.cppm"
        alpha_manifest=root/"alpha/cx.toml"
        beta_manifest=root/"beta/cx.toml"
        controls=(
            ("default-strict",{},False,False,"Native module batch requires explicit ordinary-module --offline with 2-31 independent local providers"),
            ("private-name",{app_src:app_src.read_bytes().replace(b"alpha_choose(7)",b"alpha_private(7)",1)},True,True,"undeclared function name"),
            ("wrong-provider",{alpha_src:alpha_src.read_bytes().replace(b"sample_alpha",b"wrong_alpha",1)},True,True,"provider name or primary interface does not match"),
            ("unknown-module",{app_src:app_src.read_bytes().replace(b"import sample_beta;",b"import unknown_beta;",1)},True,True,"no explicit native module BMI mapping for unknown_beta"),
            ("provider-compile",{alpha_src:alpha_src.read_bytes().replace(b"return alpha_private(input);",b"return missing_alpha(input);")},True,True,"undeclared function name"),
            ("cycle",{alpha_manifest:alpha_manifest.read_bytes()+b'\n[dependencies]\nbeta = "workspace"\n',
                       beta_manifest:beta_manifest.read_bytes()+b'\n[dependencies]\nalpha = "workspace"\n'},False,True,"package dependency cycle"),
        )
        failures,restores={},{}
        for name,changes,batch,ordinary,reason in controls:
            original={p:p.read_bytes() for p in changes}
            for p,value in changes.items(): p.write_bytes(value)
            before=set(parent.iterdir())
            old={p:p.read_bytes() for p in previous}
            report,trace=invoke(name,"run",None,batch,False,False,ordinary)
            diag=json.dumps(report,ensure_ascii=False)
            assert reason in diag,(name,report)
            assert report["error"]["code"]==("cycle" if name=="cycle" else "module"),report
            site={"private-name":(app_src,6,9),"wrong-provider":(alpha_src,1,1),
                  "unknown-module":(app_src,2,1),"provider-compile":(alpha_src,7,12)}
            if name in site:
                source,line,column=site[name]
                assert f"{source}:{line}:{column}" in diag,(name,report)
            assert report.get("ok") is not True and not report.get("outputs"),report
            if batch: assert all(not v.exists() for v in trace["batches"][0].values())
            assert all(p.read_bytes()==value for p,value in old.items())
            assert set(parent.iterdir())==before
            failures[name]={"report":report,"newProductsAbsent":True,"priorProductsUnchanged":True,"staleExecution":False}
            for p,value in original.items(): p.write_bytes(value)
            restores[name],previous=successful(name+"-restored","run")
        result={"build":good,"run":ran,"refusals":failures,"restored":restores,
                "elapsedSeconds":time.monotonic()-started,"observedWork":{"steps":actions,
                **{k:sum(r[k] for r in actions) for k in ("batchInvocations","nativeLinks","targetRuns","driverQueries")}}}
        if receipts: (receipts/"observation.json").write_text(json.dumps(result,indent=2))
        print(json.dumps(result,ensure_ascii=False))


if __name__=="__main__":main()
