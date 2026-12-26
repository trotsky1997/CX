#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual local Native package DAG build/link/run and refusal gate."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s11_native_machine_elf import read_tables, defined_function, call_relocations
from s13_native_linker_observe import accepted_link_facts, exact_global
from s15_native_sdk_layout import sdk_link_proof
from s24_native_dag_observe import observed_children, actual_success, actual_failure, schedule_observation, PRODUCT_NEEDS


def symbol_witness(objects):
    pairs = (("left","core","left_value","core_value",1),("right","core","right_value","core_value",2),
             ("app","left","main","left_value",2),("app","right","main","right_value",2))
    witnesses=[]
    for caller,provider,source,target,expected_calls in pairs:
        sections,symbols=read_tables(objects[caller].read_bytes())
        provider_sections,provider_symbols=read_tables(objects[provider].read_bytes())
        src=defined_function(sections,symbols,{source})
        dst=exact_global(provider_symbols,target,True)
        incoming=exact_global(symbols,target,False)
        _,calls=call_relocations(sections,symbols,src,target,external=True,minimum_calls=expected_calls)
        assert len(calls)==len({(c["section"],c["offset"]) for c in calls})==expected_calls
        assert dst["binding"]==incoming["binding"]==1
        witnesses.append({"consumer":caller,"provider":provider,"symbol":target,"callRelocations":calls})
    return witnesses


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx,cxc=args.cx.resolve(),args.cxc.resolve()
    fixture=Path(__file__).resolve().parent/"fixtures/s24-native-dag"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts: receipts.mkdir(parents=True,exist_ok=True)
    if args.work: args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s24-native-dag-",dir=args.work) as tmp:
        root=Path(tmp).resolve()
        shutil.copytree(fixture,root,dirs_exist_ok=True)
        env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
        trace_dir=root/"process-observations"
        trace_dir.mkdir()
        actions=[]
        started=time.monotonic()

        def invoke(label,argv,expected):
            begin=time.monotonic()
            prefix=trace_dir/label
            result=subprocess.run([args.strace,"-ff","-ttt","-e","trace=execve,exit_group,connect",
                                   "-s","16384","-o",str(prefix),str(cx),"--json",*argv,"--offline"],
                                  cwd=root,env=env,text=True,capture_output=True,timeout=180)
            files=sorted(trace_dir.glob(label+".*"))
            if receipts:
                for trace in files: shutil.copyfile(trace,receipts/trace.name)
                for ext,value in (("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+ext)).write_text(value)
            assert (result.returncode==expected if expected is not None else result.returncode!=0), (label,result)
            events=observed_children(files,cx,cxc,root)
            doc=json.loads(result.stdout)
            report=doc.get("data",doc)
            actions.append({"step":label,"elapsedSeconds":time.monotonic()-begin,
                            "compilerInvocations":sum(e["kind"]=="compile" for e in events),
                            "nativeLinks":sum(e["kind"]=="link" for e in events),
                            "targetRuns":sum(e["kind"]=="target" for e in events),
                            "driverQueries":sum(e["kind"]=="query" for e in events),"events":events})
            return report,events

        lock=root/"cx.lock"
        _,events=invoke("package-lock",["lock","-p","app"],0)
        actual_failure(events)
        exact_lock=lock.read_bytes()
        requests=json.loads(exact_lock)["requests"]
        assert len(requests)==1
        row=next(iter(requests.values()))
        assert row["packageOnly"] is True and set(row["packages"])=={"app","core","left","right"}

        def successful(label,command,jobs):
            report,events=invoke(label,[command,"--mode","ordinary-native","-p","app","--locked","-j",str(jobs)],
                                 42 if command=="run" else 0)
            peak=actual_success(events,jobs,command=="run")
            assert report["nativePackageMode"]=="ordinary-native"
            schedule_observation(report["nativeSchedule"],jobs)
            graph=report["packageActionGraph"]
            assert graph["schema"]=="cx-package-action-graph/1" and graph["status"]=="resolved"
            assert graph["roots"]==["product/app"]
            assert {row["id"]:set(row["needs"]) for row in graph["actions"]}=={
                key:needs for key,needs in PRODUCT_NEEDS.items() if key!="link/app"}
            assert graph["request"]==next(iter(requests))
            if command=="run":
                assert report["format"]=="cx-process/1" and report["exitCode"]==42,report
                build=report["build"]
            else:
                assert report["status"]=="linked",report
                build=report
            assert build["compiled"]==4 and build["cached"]==0,build
            assert set(report["packageObjects"])=={"app","left","right","core"}
            objects={name:absolute(paths[0],root) for name,paths in report["packageObjects"].items()}
            assert all(len(paths)==1 for paths in report["packageObjects"].values())
            assert len(set(objects.values()))==4 and all(p.is_file() and p.is_relative_to(root) for p in objects.values())
            assert len(report["units"])==4
            assert {u["package"] for u in report["units"]}==objects.keys()
            compile_by_package={e["package"]: e for e in events if e["kind"]=="compile"}
            for u in report["units"]:
                obj=objects[u["package"]]
                assert u["mode"]=="ordinary-native" and "nativeSafety" not in u
                assert absolute(u["source"],root)==root/u["package"]/"main.cpp"
                assert absolute(u["object"],root)==obj and u["objectBytes"]==obj.stat().st_size
                assert absolute(u["stagedObject"],root)==Path(compile_by_package[u["package"]]["output"])
                assert not Path(u["stagedObject"]).exists()
                assert not Path(str(obj)+".native-safety.jsonl").exists()
            app=absolute(report["outputs"]["app"],root)
            assert app.is_file() and app.is_relative_to(root)
            link=build["linkDetails"]["app"]["nativeLink"]
            image=accepted_link_facts(link,app.read_bytes(),1,0)
            sdk_link_proof(link,cxc.parent.parent,0)
            if command=="run":
                target=next(e for e in events if e["kind"]=="target")
                assert Path(target["exe"])==app
            # Read real emitted object bytes and verify every actual cross-package
            # symbol/relocation edge rather than merely trusting a schedule.
            symbols=symbol_witness(objects)
            assert lock.read_bytes()==exact_lock
            if receipts:
                for name,obj in objects.items(): shutil.copyfile(obj,receipts/(label+"-"+name+".o"))
                shutil.copyfile(app,receipts/(label+"-app"))
            return {"schedule":report["nativeSchedule"],"processPeak":peak,"image":image,
                    "crossPackageCalls":symbols,"app":str(app)},list(objects.values())+[app]

        good,previous=successful("parallel-build","build",2)
        ran,previous=successful("parallel-run","run",2)
        failures,restores={},{}
        # The package-only lock identifies the same selected context for the
        # explicitly ordinary Native route. Default Strict must not downgrade.
        controls=(
            ("default-strict",None,None,None),
            ("core-compile",root/"core/main.cpp",b'extern "C" int core_value(int input) noexcept { return missing_value(input); }\n',"core"),
            ("left-compile",root/"left/main.cpp",b'extern "C" int left_value(int input) noexcept { return missing_value(input); }\n',"left"),
            ("stale-lock",root/"app/cx.toml",(root/"app/cx.toml").read_bytes().replace(b"0.1.0",b"0.1.1"),None),
        )
        def artifact_files():
            # Snapshot only task-owned native products; no content digests.
            return set((root/".cx/native-dag").rglob("*"))
        for name,source,changed,bad_package in controls:
            original=source.read_bytes() if source else None
            if source: source.write_bytes(changed)
            old={p:p.read_bytes() for p in previous}
            before=artifact_files()
            argv=["run","-p","app","--locked","-j","2"]
            if name!="default-strict": argv.extend(["--mode","ordinary-native"])
            rejected,events=invoke(name,argv,None)
            actual_failure(events,bad_package)
            assert rejected.get("ok") is not True and not rejected.get("outputs"),rejected
            diagnostic=json.dumps(rejected,ensure_ascii=False)
            if bad_package:
                assert "undeclared function name" in diagnostic and bad_package+"/main.cpp" in diagnostic,diagnostic
                assert any(d.get("line")==1 and d.get("column")==changed.decode().index("missing_value")+1
                           and str(d.get("source","")).endswith(bad_package+"/main.cpp")
                           for d in rejected.get("diagnostics",[])),rejected
                schedule_observation(rejected["safety"]["nativeSchedule"],2,bad_package)
            elif name=="default-strict":
                assert rejected["error"]["code"]=="compiler" and "native CXC currently supports selected local source-only project targets" in diagnostic,diagnostic
            else:
                assert rejected["error"]["code"]=="locked",rejected
            assert all(p.read_bytes()==value for p,value in old.items())
            assert all(not Path(e["output"]).exists() for e in events if e["kind"]=="compile")
            assert artifact_files()==before
            assert lock.read_bytes()==exact_lock
            failures[name]={"report":rejected,"priorProductsUnchanged":True,"newProductsAbsent":True,"targetExecuted":False}
            if source: source.write_bytes(original)
            restored,previous=successful(name+"-restored","run",2)
            restores[name]=restored
        result={"build":good,"run":ran,"refusals":failures,"restored":restores,
                "elapsedSeconds":time.monotonic()-started,"observedWork":{"steps":actions,
                **{key:sum(row[key] for row in actions) for key in
                   ("compilerInvocations","nativeLinks","targetRuns","driverQueries")}}}
        if receipts: (receipts/"observation.json").write_text(json.dumps(result,indent=2))
        print(json.dumps(result,ensure_ascii=False))


if __name__=="__main__": main()
