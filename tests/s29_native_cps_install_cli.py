#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native CPS producer/transactional install/offline consumer witness."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute,exec_receipts,flag_path,FORBIDDEN
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
from s16_native_sdk_trace import trace_observation
from s29_native_cps_install_observe import DESCRIPTOR,HEADER,ARCHIVE,RECEIPT,EXTRA,installed_observation,archive_identity,consumer_calls


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--archive-builder",type=Path,required=True,help="actual Native SDK installer script containing archive_bytes")
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx,cxc,builder=args.cx.resolve(),args.cxc.resolve(),args.archive_builder.resolve()
    fixture=Path(__file__).resolve().parent/"fixtures/s29-cps-install"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts:receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    spec=importlib.util.spec_from_file_location("actual_cxc_sdk_archive_builder",builder)
    assert spec and spec.loader
    archive_builder=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(archive_builder)
    assert callable(archive_builder.archive_bytes)
    with tempfile.TemporaryDirectory(prefix="s29-native-cps-",dir=args.work) as tmp:
        root=Path(tmp).resolve()
        shutil.copytree(fixture,root,dirs_exist_ok=True)
        producer=root/"producer";distribution=producer/"distribution";consumer=root/"consumer"
        installed=root/"installed";native_sdk=cxc.parent.parent
        source_descriptor=distribution/DESCRIPTOR
        public_source=producer/"choose.cpp";unused_source=producer/"unused.cpp"
        compile_dir=root/"production";compile_dir.mkdir()
        members={"choose.obj":compile_dir/"choose.obj","unused.obj":compile_dir/"unused.obj"}
        env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
        actions=[];started=time.monotonic()

        def invoke(label,argv,cwd,expected=0):
            trace=root/(label+".exec")
            before=time.monotonic()
            result=subprocess.run([args.strace,"-f","-yy","-e","trace=execve,open,openat,openat2,connect",
                                   "-s","32768","-o",str(trace),*map(str,argv)],cwd=cwd,env=env,
                                  text=True,capture_output=True,timeout=180)
            raw=trace.read_text()
            if receipts:
                for ext,content in (("exec",raw),("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+ext)).write_text(content)
            assert (result.returncode==expected if expected is not None else result.returncode!=0),(label,result)
            rows=exec_receipts(raw);assert rows
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                           for line in raw.splitlines()),raw
            compiles=[];links=[];targets=[];queries=[]
            for row in rows:
                exe=absolute(row["exe"],cwd);argv0=row["argv"]
                assert not FORBIDDEN.search(exe.name) and exe.name not in ("as","ar","llvm-as","llvm-ar"),row
                if exe==cx:continue
                if exe==cxc:
                    if "-c" in argv0:
                        assert "--backend=native" in argv0 and "--compile-device=cpu" in argv0
                        compiles.append(row)
                    elif "--linker=cxclinker" in argv0:
                        assert "--backend=native" in argv0
                        links.append(row)
                    else:
                        assert any(a in argv0 for a in ("--version","sdk")),row
                        queries.append(row)
                else:
                    assert exe.is_relative_to(consumer) and exe.name=="cps-consumer",row
                    targets.append(exe)
            activity=trace_observation(raw,cxc,cwd)
            actions.append({"step":label,"elapsedSeconds":time.monotonic()-before,
                            "cxInvocations":sum(absolute(row["exe"],cwd)==cx for row in rows),
                            "nativeCompiles":len(compiles),"nativeLinks":len(links),
                            "targetRuns":len(targets),"driverQueries":len(queries)})
            return result,compiles,links,targets,activity

        def compile_producer(label,source,obj):
            _,compiles,links,targets,_=invoke(label,[cxc,"--backend=native","--target=linux","--compile-device=cpu",
              "-std=c++23","-O0","-nostdinc","-nostdinc++",f"--sysroot={native_sdk/'sysroot'}",
              "-c",source,"-o",obj],producer)
            assert len(compiles)==1 and not links and not targets
            assert flag_path(compiles[0]["argv"],"-o",producer)==obj and obj.is_file()
            if receipts:shutil.copyfile(obj,receipts/(label+".obj"))

        def archive_producer(label):
            # The actual current CXC SDK's indexed archive builder consumes
            # genuine emitted Native ELF members; no external ar/linker.
            data=archive_builder.archive_bytes([(name,path.read_bytes()) for name,path in members.items()])
            assert isinstance(data,bytes) and data
            output=distribution/ARCHIVE
            output.parent.mkdir(parents=True,exist_ok=True)
            output.write_bytes(data)
            proof=archive_identity(output,members)
            if receipts:shutil.copyfile(output,receipts/(label+".a"))
            return proof

        compile_producer("producer-chosen",public_source,members["choose.obj"])
        compile_producer("producer-unused",unused_source,members["unused.obj"])
        produced={"initial":archive_producer("producer-archive")}
        initial_archive=(distribution/ARCHIVE).read_bytes()
        initial_descriptor=source_descriptor.read_bytes()
        initial_source=public_source.read_bytes()

        def install_argv(prefix=installed,descriptor=source_descriptor):
            return [cx,"--json","interop","cps","install","--from",descriptor,"--prefix",prefix,
                    "--component","api","--configuration","Release","--target","linux-x64"]

        def install(label,version,status,copied,reused,published):
            result,compiles,links,targets,_=invoke(label,install_argv(),root)
            assert not compiles and not links and not targets
            report=json.loads(result.stdout);report=report.get("data",report)
            proof=installed_observation(report,distribution,installed,version,status,copied,reused,published)
            if receipts:
                for file in (DESCRIPTOR,HEADER,ARCHIVE,RECEIPT):
                    shutil.copyfile(installed/file,receipts/(label+"-"+file.name))
            return proof

        installs={"initial":install("install-initial","1.0.0","installed",2,0,1)}
        receipt_bytes=(installed/RECEIPT).read_bytes()
        descriptor_bytes=(installed/DESCRIPTOR).read_bytes()
        installs["unchanged"]=install("install-unchanged","1.0.0","unchanged",0,2,0)
        assert (installed/RECEIPT).read_bytes()==receipt_bytes and (installed/DESCRIPTOR).read_bytes()==descriptor_bytes

        def lock(label):
            result,c,l,t,_=invoke(label,[cx,"--json","lock","--offline"],consumer)
            assert not c and not l and not t
            assert (consumer/"cx.lock").is_file()
            data=json.loads((consumer/"cx.lock").read_text())
            assert data["format"]==1 and len(data["requests"])==1
            row=next(iter(data["requests"].values()))
            assert row["schema"]==2 and row["resolver"]==2 and row["packageOnly"] is True
            assert row["roots"]==["s29-cps-consumer"] and "compiler" not in row
            leaf=[v for v in row["packages"].values() if v.get("provider")=="cps"]
            assert len(leaf)==1 and len(row["packages"])==2
            material=leaf[0]["config"]["installedCps"]["nativeMaterial"]
            assert leaf[0]["editable"] is False and material["scope"]=="native-cps-installed-v1"
            assert material["prefix"]==str(installed) and material["descriptor"]==str(installed/DESCRIPTOR)
            assert material["version"]==json.loads((installed/DESCRIPTOR).read_text())["version"]
            if receipts:shutil.copyfile(consumer/"cx.lock",receipts/(label+".lock"))
            return data

        locks={"initial":lock("lock-initial")}
        lock_file=consumer/"cx.lock"
        old_lock=lock_file.read_bytes()
        successful={}
        prior=[]

        def consume(label,expected,require_link=None,cold=False):
            result,compiles,links,targets,activity=invoke(label,[cx,"--json","run","--mode","ordinary-native","--locked","--offline"],consumer,expected)
            assert len(compiles)<=1 and len(links)<=1 and len(targets)==1
            if cold:assert len(compiles)==len(links)==1
            if require_link is not None:assert len(links)==require_link
            report=json.loads(result.stdout);report=report.get("data",report)
            assert report["format"]=="cx-process/1" and report["exitCode"]==expected
            assert report["nativePackageMode"]=="ordinary-native"
            work=report["incremental"]
            assert work["compilerActions"]==work["compiledUnits"]==len(compiles)
            assert work["reusedUnits"]==1-len(compiles)
            assert work["linkActions"]==len(links) and work["reusedLink"] is (not bool(links))
            exe=absolute(report["executable"],consumer)
            assert targets==[exe] and exe.is_file()
            [unit]=report["units"]
            assert unit["mode"]=="ordinary-native" and "nativeSafety" not in unit
            assert unit["state"]==("compiled" if compiles else "reused")
            obj=absolute(unit["object"],consumer);assert obj.is_file()
            assert absolute(unit["source"],consumer)==consumer/"main.cpp"
            dep=unit["dependencyFacts"]
            assert str(installed/HEADER) in {row["path"] for row in dep["inputs"]}
            assert str(distribution/HEADER) not in {row["path"] for row in dep["inputs"]}
            opens=[row for row in activity if row["mode"]=="compile"]
            if compiles:
                c=compiles[0]
                assert "--strict" not in c["argv"] and f"--sysroot={native_sdk/'sysroot'}" in c["argv"]
                staged=flag_path(c["argv"],"-o",consumer)
                assert staged.name==obj.name
                assert len(opens)==1 and str(installed/HEADER) in opens[0]["opened"]
                assert str(distribution/HEADER) not in opens[0]["opened"]
                assert str(installed/EXTRA) not in opens[0]["opened"]
                assert str(distribution/EXTRA) not in opens[0]["opened"]
            else:
                staged=obj
                assert not opens and prior and obj==prior[0]
            link_opens=[row for row in activity if row["mode"]=="link"]
            if links:
                l=links[0]
                assert f"--sysroot={native_sdk/'sysroot'}" in l["argv"]
                assert str(installed/ARCHIVE) in l["argv"] and str(distribution/ARCHIVE) not in l["argv"]
                link_inputs=[absolute(a,consumer) for a in l["argv"] if a.endswith((".o",".obj",".a"))]
                assert staged in link_inputs and installed/ARCHIVE in link_inputs and len(link_inputs)==2
                assert len(link_opens)==1 and str(installed/ARCHIVE) in link_opens[0]["opened"]
            else:
                assert not link_opens and prior and exe==prior[1]
            facts=report["build"]["linkDetails"]["s29-cps-consumer"]["nativeLink"]
            image=accepted_link_facts(facts,exe.read_bytes(),2,1)
            sdk_link_proof(facts,native_sdk,0)
            calls=consumer_calls(obj,installed/ARCHIVE)
            evidence=report["nativeCps"]
            assert len(evidence)==1 and evidence[0]["package"]=="Choice"
            assert evidence[0]["version"]==json.loads((installed/DESCRIPTOR).read_text())["version"]
            assert evidence[0]["bodySafety"]=="unproved" and evidence[0]["scope"]=="native-cps-installed-v1"
            assert evidence[0]["target"]=="linux-x64" and evidence[0]["prefix"]==str(installed)
            assert evidence[0]["descriptor"]==str(installed/DESCRIPTOR)
            assert evidence[0]["includeDirectories"]==[str(installed/"include")]
            assert {(r["component"],r["configuration"]) for r in evidence[0]["selected"]}=={("api","Release"),("headers","Release")}
            assert evidence[0]["files"]==json.loads((installed/RECEIPT).read_text())["files"]
            assert evidence[0]["archives"]==[str(installed/ARCHIVE)]
            assert evidence[0]["headers"]==[str(installed/HEADER)]
            if receipts:
                shutil.copyfile(obj,receipts/(label+".o"));shutil.copyfile(exe,receipts/(label+"-app"))
            return {"image":image,"calls":calls,"linkProof":facts,"dependencyFacts":dep,
                    "headerOpens":opens[0]["opened"] if opens else [],"incremental":work,"nativeCps":evidence,
                    "exit":expected},[obj,exe]

        successful["initial"],prior=consume("consume-initial",42,cold=True)
        failures={}
        def reject(label,argv,cwd,reason,code,detail=None,source=None):
            old={file:file.read_bytes() for file in prior}
            result,c,l,t,_=invoke(label,argv,cwd,None)
            assert reason in result.stdout+result.stderr,(label,result)
            doc=json.loads(result.stdout)
            assert doc["error"]["code"]==code,doc
            if detail is not None:
                assert doc["safety"]["provider"]=="cps" and doc["safety"]["code"]==detail,doc
                if source is not None:assert doc["safety"]["source"]==str(source),doc
            assert not c and not l and not t
            assert all(file.read_bytes()==value for file,value in old.items())
            failures[label]={"diagnostic":result.stdout+result.stderr,"previousProductsUnchanged":True,
                             "noLinkOrTarget":True}
        run_argv=[cx,"--json","run","--mode","ordinary-native","--locked","--offline"]
        reject("default-strict",[cx,"--json","run","--locked","--offline"],consumer,"installed CPS body safety is unproved; use explicit --mode ordinary-native","cps","unproved-bodies")
        assert lock_file.read_bytes()==old_lock

        # Real changed source and emitted object/archive, not a forged CPS
        # manifest update or fabricated library. Actual public header stays.
        public_source.write_bytes(initial_source.replace(b"return 42;",b"return 43;"))
        compile_producer("producer-changed",public_source,members["choose.obj"])
        produced["changed"]=archive_producer("producer-archive-changed")
        assert (distribution/ARCHIVE).read_bytes()!=initial_archive
        doc=json.loads(initial_descriptor)
        doc["version"]="1.0.1"
        source_descriptor.write_text(json.dumps(doc,indent=2)+"\n")
        installs["update"]=install("install-update","1.0.1","updated",1,1,1)
        assert installs["update"]["work"]["copiedBytes"]==(installed/ARCHIVE).stat().st_size
        updated_receipt=(installed/RECEIPT).read_bytes()
        updated_descriptor=(installed/DESCRIPTOR).read_bytes()
        reject("stale-lock",run_argv,consumer,"the explicit CPS selection differs from the retained package lock","cps","locked",installed/DESCRIPTOR)
        assert lock_file.read_bytes()==old_lock
        locks["updated"]=lock("lock-updated")
        assert lock_file.read_bytes()!=old_lock
        updated_lock=lock_file.read_bytes()
        successful["updated"],prior=consume("consume-updated",43,require_link=1)

        # Missing installed physical material cannot authorize a retained
        # executable. Restore exact bytes, retain the matching lock.
        for name,relative in (("missing-header",HEADER),("missing-archive",ARCHIVE)):
            path=installed/relative;backup=root/(name+".saved")
            path.rename(backup)
            reject(name,run_argv,consumer,"CPS selected installed file is missing, linked or not a regular file","cps","installed-material",path)
            backup.rename(path)
            assert lock_file.read_bytes()==updated_lock
            successful[name+"-restored"],prior=consume(name+"-restored",43)

        # A malformed or incomplete source installation never replaces
        # the prior valid managed prefix. Test source-local missing file.
        source_header=distribution/HEADER;backup=root/"source-header.saved"
        source_header.rename(backup)
        reject("missing-source-header",install_argv(),root,"expected bounded ordinary declared file: "+str(source_header),"cps-material")
        backup.rename(source_header)
        assert (installed/RECEIPT).read_bytes()==updated_receipt
        assert (installed/DESCRIPTOR).read_bytes()==updated_descriptor
        invalid=json.loads(source_descriptor.read_text())
        invalid["components"]["headers"]["file_sets"][0]["files"]=["../outside.hpp"]
        good_source_descriptor=source_descriptor.read_bytes()
        source_descriptor.write_text(json.dumps(invalid,indent=2)+"\n")
        reject("unsafe-source-path",install_argv(),root,"invalid component usage attributes: headers","invalid_component")
        source_descriptor.write_bytes(good_source_descriptor)
        assert (installed/RECEIPT).read_bytes()==updated_receipt
        assert (installed/DESCRIPTOR).read_bytes()==updated_descriptor

        unowned=root/"unowned";unowned.mkdir()
        sentinel=unowned/"keep.txt";sentinel.write_text("task-owned unrelated data\n")
        reject("unowned-destination",install_argv(unowned),root,"expected bounded ordinary declared file: "+str(unowned/RECEIPT),"cps-material")
        assert list(unowned.iterdir())==[sentinel] and sentinel.read_text()=="task-owned unrelated data\n"
        assert lock_file.read_bytes()==updated_lock
        successful["post-install-refusals"],prior=consume("post-install-refusals",43)

        # Reinstall actual original producer bytes and exact descriptor,
        # restore package selection via explicit lock, then run42.
        public_source.write_bytes(initial_source)
        (distribution/ARCHIVE).write_bytes(initial_archive)
        source_descriptor.write_bytes(initial_descriptor)
        installs["restored"]=install("install-original","1.0.0","updated",1,1,1)
        locks["restored"]=lock("lock-original")
        successful["restored"],prior=consume("consume-original",42,require_link=1)
        output={"produced":produced,"installs":installs,"locks":locks,"successful":successful,
                "refusals":failures,"elapsedSeconds":time.monotonic()-started,
                "observedWork":{"steps":actions,**{key:sum(row[key] for row in actions) for key in
                 ("cxInvocations","nativeCompiles","nativeLinks","targetRuns","driverQueries")}}}
        if receipts:(receipts/"observation.json").write_text(json.dumps(output,indent=2))
        print(json.dumps(output,ensure_ascii=False))


if __name__=="__main__":main()
