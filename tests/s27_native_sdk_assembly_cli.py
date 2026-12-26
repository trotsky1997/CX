#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real component-selective Native SDK assembly and independent consumption."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from s01_native_first_dogfood_cli import absolute,exec_receipts,flag_path,policy_ok,safety_report,FORBIDDEN
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import MANIFEST,HEADERS,INCLUDE,ARCHIVE,MODULE_BMI,MODULE_OBJECT,sdk_link_proof
from s16_native_sdk_trace import trace_observation,header_accesses,component_accesses
from s27_native_sdk_assembly_observe import CORE,MODULAR,assembly_report,install_trace,optional_paths,module_call_witness


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--installer",type=Path,required=True)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx,cxc,installer=args.cx.resolve(),args.cxc.resolve(),args.installer.resolve()
    fixture=Path(__file__).resolve().parent/"fixtures/s27-native-sdk-assembly"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts:receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s27-native-sdk-",dir=args.work) as tmp:
        root=Path(tmp).resolve()
        project=root/"project"
        shutil.copytree(fixture,project)
        module_project=project/"module-app"
        core=root/"core-sdk";modular=root/"modular-sdk"
        actions=[]
        started=time.monotonic()

        def invoke(label,argv,cwd,driver=None,expected=0):
            trace=root/(label+".exec")
            env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"}
            if driver:env["CX_CXC"]=str(driver)
            begin=time.monotonic()
            result=subprocess.run([args.strace,"-f","-yy","-e","trace=execve,open,openat,openat2,connect",
                                  "-s","32768","-o",str(trace),*map(str,argv)],cwd=cwd,env=env,
                                  text=True,capture_output=True,timeout=180)
            raw=trace.read_text()
            if receipts:
                for suffix,content in (("exec",raw),("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+suffix)).write_text(content)
            assert (result.returncode==expected if expected is not None else result.returncode!=0),(label,result)
            records=exec_receipts(raw)
            assert records
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in raw.splitlines())
            assert all(not FORBIDDEN.search(Path(row["exe"]).name) and Path(row["exe"]).name not in ("as","llvm-as","ar","llvm-ar") for row in records)
            activity=trace_observation(raw,driver,cwd) if driver else []
            work={"step":label,"elapsedSeconds":time.monotonic()-begin,
                  "compilerInvocations":sum("-c" in row["argv"] for row in records),
                  "internalLinks":sum("--linker=cxclinker" in row["argv"] for row in records),
                  "targetRuns":sum(Path(row["exe"]).name in ("assembled","sdk-module-consumer","runtime-app") for row in records),
                  "selectedDriverQueries":sum(driver is not None and absolute(row["exe"],cwd)==driver and
                    ("sdk" in row["argv"] or "--version" in row["argv"]) for row in records)}
            actions.append(work)
            return result,records,activity,work

        def install(label,prefix,components):
            assert not prefix.exists()
            argv=[sys.executable,installer,"--compiler",cxc,"--root",prefix,"--target","linux-x64","--json"]
            if components==MODULAR:argv.extend(["--component","modules"])
            result,records,_,work=invoke(label,argv,root)
            observed=install_trace(records,installer,cxc,prefix,root,components==MODULAR)
            report=json.loads(result.stdout)
            assert report["schema"]=="cxc.native-sdk-install.v1" and report["accepted"] is True
            assert report["root"]==str(prefix) and report["driver"]==str(prefix/"bin/cxc")
            assert report["sysroot"]==str(prefix/"sysroot") and report["archive"]==str(prefix/ARCHIVE)
            assert report["selectedComponents"]==list(components)
            assert report["headerFiles"]==8 and report["archiveMembers"]==2
            assert report["installedBytes"]>0 and report["runtimeObjectBytes"]>0
            proof=assembly_report(report["discovery"],prefix,components,components)
            if components==MODULAR:
                assert report["moduleBmiBytes"]==(prefix/MODULE_BMI).stat().st_size
                assert report["moduleObjectBytes"]==(prefix/MODULE_OBJECT).stat().st_size
                assert report["moduleRecords"]==2 and report["moduleCompileElapsedNs"]>0
            else:
                assert report["moduleBmiBytes"]==report["moduleObjectBytes"]==report["moduleRecords"]==report["moduleCompileElapsedNs"]==0
                assert not (prefix/MODULE_BMI).exists() and not (prefix/MODULE_OBJECT).exists()
            return {"install":report,"assembly":proof,"observed":observed}

        assembled={"core":install("install-core",core,CORE),"modules":install("install-modules",modular,MODULAR)}
        core_snapshot={p:p.read_bytes() for p in (core/MANIFEST,core/ARCHIVE,*(core/INCLUDE/name for name in HEADERS))}
        core_driver_identity=(core/"bin/cxc").stat()
        bmi_path,obj_path=modular/MODULE_BMI,modular/MODULE_OBJECT

        def query(label,prefix,installed,selected,through_cx):
            driver=prefix/"bin/cxc"
            argv=([cx,"--json","toolchain","show","--target","linux-x64"] if through_cx else
                  [driver,"sdk","inspect","--root",prefix,"--target","linux-x64","--json"])
            # Default core selection with no optional query flag, explicit
            # modules selection asks for exactly the real closure.
            if selected==MODULAR:argv.extend(["--component","modules"])
            result,records,activity,work=invoke(label,argv,project,driver)
            assert work["compilerInvocations"]==work["internalLinks"]==work["targetRuns"]==0
            doc=json.loads(result.stdout)
            report=doc.get("data",doc)
            if through_cx:report=report["nativeSdk"]
            proof=assembly_report(report,prefix,installed,selected)
            proof["actualOptionalOpens"]=optional_paths(activity,prefix,selected==MODULAR)
            return proof

        queries={}
        queries["core-direct"]=query("core-direct",core,CORE,CORE,False)
        queries["core-cx"]=query("core-cx",core,CORE,CORE,True)
        queries["modular-core-direct"]=query("modular-core-direct",modular,MODULAR,CORE,False)
        queries["modular-core-cx"]=query("modular-core-cx",modular,MODULAR,CORE,True)
        queries["modular-direct"]=query("modular-direct",modular,MODULAR,MODULAR,False)
        queries["modular-cx"]=query("modular-cx",modular,MODULAR,MODULAR,True)

        def core_run(label,prefix,installed):
            driver=prefix/"bin/cxc"
            result,records,activity,work=invoke(label,[cx,"--json","run","--offline"],project,driver,42)
            assert work["compilerInvocations"]==work["internalLinks"]==work["targetRuns"]==1
            doc=json.loads(result.stdout);report=doc.get("data",doc)
            assert report["exitCode"]==42
            assembly_report(report["compiler"]["nativeSdk"],prefix,installed,CORE)
            optional_paths(activity,prefix,False)
            physical=header_accesses(activity,prefix,[INCLUDE/name for name in ("cstdint","climits","stdint.h","limits.h")])
            archive=component_accesses(activity,prefix/ARCHIVE)
            compile_row=next(row for row in records if "-c" in row["argv"])
            assert "--strict" in compile_row["argv"]
            obj=flag_path(compile_row["argv"],"-o",project)
            policy,summary,diagnostics=safety_report(Path(str(obj)+".native-safety.jsonl"))
            assert policy_ok(policy,summary) and not diagnostics and summary["objectBytes"]==obj.stat().st_size
            exe=absolute(report["executable"],project)
            facts=report["build"]["linkDetails"]["s27-native-sdk-assembly"]["nativeLink"]
            image=accepted_link_facts(facts,exe.read_bytes(),1,0)
            sdk_link_proof(facts,prefix,0)
            return {"headerOpens":physical,"archiveOpen":archive,"safety":summary,"image":image}

        cores={"minimal":core_run("core-use-minimal",core,CORE),
               "modular":core_run("core-use-modular",modular,MODULAR)}

        def runtime_run():
            driver=core/"bin/cxc"
            src=project/"ordinary/runtime.cpp"
            result_dir=root/"runtime";result_dir.mkdir()
            obj=result_dir/"runtime.obj";exe=result_dir/"runtime-app";facts=result_dir/"link.json"
            common=[driver,"--backend=native","--compile-device=cpu",f"--sysroot={core/'sysroot'}"]
            _,_,activity,work=invoke("runtime-compile",[*common,"-std=c++26","-nostdinc","-nostdinc++","-O0","-c",src,"-o",obj],project,driver)
            assert work["compilerInvocations"]==1
            physical=header_accesses(activity,core,[INCLUDE/name for name in ("cstring","string.h","cstddef","stddef.h","cstdint","stdint.h")])
            _,_,activity,work=invoke("runtime-link",[*common,obj,"--linker=cxclinker","--link-facts",facts,"-o",exe],project,driver)
            assert work["internalLinks"]==1
            archive=component_accesses(activity,core/ARCHIVE)
            link=json.loads(facts.read_text())
            image=accepted_link_facts(link,exe.read_bytes(),1,2)
            sdk_link_proof(link,core,2)
            _,_,_,work=invoke("runtime-run",[exe],project,driver,42)
            assert work["targetRuns"]==1
            if receipts:
                shutil.copyfile(obj,receipts/"runtime.obj")
                shutil.copyfile(facts,receipts/"runtime-link.json")
            return {"headerOpens":physical,"archiveOpen":archive,"proof":link,"image":image}

        runtime=runtime_run()

        def module_run(label):
            driver=modular/"bin/cxc"
            result,records,activity,work=invoke(label,[cx,"--json","run","--mode","ordinary-module","--offline"],module_project,driver,42)
            assert work["compilerInvocations"]==work["internalLinks"]==work["targetRuns"]==1
            report=json.loads(result.stdout);report=report.get("data",report)
            proof=assembly_report(report["compiler"]["nativeSdk"],modular,MODULAR,MODULAR)
            assert report["nativeSdkModule"]==proof["discovery"]["components"]["modules"]
            assert report["moduleImportMode"]=="ordinary-native"
            assert set(report["outputs"])=={"app","importerObject"}
            obj=absolute(report["outputs"]["importerObject"],module_project)
            exe=absolute(report["outputs"]["app"],module_project)
            imported=report["nativeModuleImport"]
            assert imported["accepted"] is True and imported["safety"]=="ordinary-native" and imported["bodySafety"]=="unproved"
            assert imported["cxxEdition"]==23 and imported["modulesLoaded"]==1 and imported["importRequests"]==1
            assert imported["typedBindings"]==2 and imported["importedCalls"]==4 and imported["bmiRecordsRead"]==2
            [module]=imported["modules"];assert module["name"]=="cx.sdk" and absolute(module["bmi"],module_project)==bmi_path
            compile_row=next(row for row in records if "-c" in row["argv"])
            assert "--strict" not in compile_row["argv"] and f"--module-import=cx.sdk={bmi_path}" in compile_row["argv"]
            link_row=next(row for row in records if "--linker=cxclinker" in row["argv"])
            link_inputs={absolute(a,module_project) for a in link_row["argv"] if a.endswith((".o",".obj"))}
            staged_obj=flag_path(compile_row["argv"],"-o",module_project)
            assert staged_obj.name==obj.name and staged_obj.parent.parent==obj.parent.parent
            assert staged_obj.parent!=obj.parent and not staged_obj.parent.exists()
            assert link_inputs=={staged_obj,obj_path}
            [unit]=report["units"]
            assert absolute(unit["object"],module_project)==obj and unit["nativeModuleImport"]==imported
            assert unit["mode"]=="ordinary-native" and "nativeSafety" not in unit
            optional_paths(activity,modular,True)
            image=accepted_link_facts(report["build"]["linkDetails"]["s27-sdk-module"]["nativeLink"],exe.read_bytes(),1,0)
            sdk_link_proof(report["build"]["linkDetails"]["s27-sdk-module"]["nativeLink"],modular,0)
            calls=module_call_witness(obj,obj_path)
            if receipts:
                shutil.copyfile(obj,receipts/(label+".obj"))
                shutil.copyfile(exe,receipts/(label+"-consumer"))
            return {"assembly":proof,"importer":imported,"calls":calls,"image":image},[obj,exe]

        module,prior=module_run("module-use")
        failures={}
        def rejected(label,argv,prefix,cwd,reason):
            driver=prefix/"bin/cxc"
            previous={file:file.read_bytes() for file in prior}
            parent=prior[0].parent.parent
            old_dirs=set(parent.iterdir())
            result,records,activity,work=invoke(label,argv,cwd,driver,None)
            assert reason in result.stdout+result.stderr,(label,result)
            if label=="unknown-component-cx":
                diagnostic=json.loads(result.stdout)
                assert result.returncode==105 and diagnostic["exitCode"]==105
                assert diagnostic["format"]=="cx-error/1" and diagnostic["status"]=="invalid"
                assert diagnostic["command"]=="toolchain show" and diagnostic["ok"] is False
                assert diagnostic["error"]=={"code":"arguments","message":reason}
                assert work["selectedDriverQueries"]==0
            assert work["compilerInvocations"]==work["internalLinks"]==work["targetRuns"]==0
            assert all(file.read_bytes()==value for file,value in previous.items())
            assert set(parent.iterdir())==old_dirs
            failures[label]={"diagnostic":result.stdout+result.stderr,"newCompileLinkTargetAbsent":True}

        def cx_show(*extra):
            return [cx,"--json","toolchain","show","--target","linux-x64",*extra]
        def direct_show(prefix,*extra):
            return [prefix/"bin/cxc","sdk","inspect","--root",prefix,"--target","linux-x64","--json",*extra]

        rejected("minimal-modules-direct",direct_show(core,"--component","modules"),core,project,"native SDK module components are not installed in the selected profile")
        rejected("minimal-modules-cx",cx_show("--component","modules"),core,project,"native SDK module components are not installed in the selected profile")
        rejected("unknown-component-direct",direct_show(modular,"--component","unknown"),modular,project,"unsupported Native SDK component: unknown")
        rejected("unknown-component-cx",cx_show("--component","unknown"),modular,project,"--component: unknown not in {core,modules}")
        rejected("wrong-target-direct",[modular/"bin/cxc","sdk","inspect","--root",modular,"--target","windows-x64-gnu","--json"],modular,project,"unsupported Native SDK target")
        rejected("wrong-target-cx",[cx,"--json","toolchain","show","--target","windows-x64-gnu"],modular,project,"the Native SDK assembly supports only the local Linux x64 target")
        rejected("module-default-strict",[cx,"--json","run","--offline"],modular,module_project,"installed Native SDK modules require an explicit ordinary-module --offline local application")

        backup=root/"saved-sdk-bmi"
        bmi_bytes=bmi_path.read_bytes();object_bytes=obj_path.read_bytes()
        bmi_path.rename(backup)
        rejected("missing-bmi-direct",direct_show(modular,"--component","modules"),modular,project,"native SDK module BMI is missing, linked or not a bounded complete regular file")
        rejected("missing-bmi-cx",cx_show("--component","modules"),modular,project,"native SDK module BMI is missing, linked or not a bounded complete regular file")
        rejected("missing-bmi-run",[cx,"--json","run","--mode","ordinary-module","--offline"],modular,module_project,"native SDK module BMI is missing, linked or not a bounded complete regular file")
        queries["missing-optional-core"]=query("missing-optional-core",modular,MODULAR,CORE,True)
        cores["missing-optional-core"]=core_run("missing-optional-core-run",modular,MODULAR)
        backup.rename(bmi_path)
        assert bmi_path.read_bytes()==bmi_bytes and obj_path.read_bytes()==object_bytes
        restored,prior=module_run("module-restored")

        absent=root/"refused-install"
        result,_,_,work=invoke("unknown-install",[sys.executable,installer,"--compiler",cxc,"--root",absent,
                            "--target","linux-x64","--component","unknown","--json"],root,None,None)
        assert "unsupported or duplicate Native SDK component selection" in (result.stdout+result.stderr) and not absent.exists()
        assert work["compilerInvocations"]==work["internalLinks"]==work["targetRuns"]==0
        assert all(path.read_bytes()==value for path,value in core_snapshot.items())
        after=(core/"bin/cxc").stat()
        assert (after.st_dev,after.st_ino,after.st_size,after.st_mtime_ns)==(
            core_driver_identity.st_dev,core_driver_identity.st_ino,core_driver_identity.st_size,core_driver_identity.st_mtime_ns)
        cores["other-sdk-restored"]=core_run("other-sdk-restored",core,CORE)

        output={"assemblies":assembled,"queries":queries,"coreRuns":cores,"runtime":runtime,
                "module":module,"moduleRestored":restored,"refusals":failures,
                "elapsedSeconds":time.monotonic()-started,"observedWork":{"steps":actions,
                **{key:sum(row[key] for row in actions) for key in ("compilerInvocations","internalLinks","targetRuns","selectedDriverQueries")}}}
        if receipts:(receipts/"observation.json").write_text(json.dumps(output,indent=2))
        print(json.dumps(output,ensure_ascii=False))


if __name__=="__main__": main()
