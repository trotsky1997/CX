#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual local Native TU and module incremental build/run observations."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute,policy_ok,safety_report
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
from s26_native_increment_observe import same_size_time_edit,native_trace,expected_trace
from s17_native_provider_observe import read_bmi
from s25_native_module_batch_observe import importer_identity


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--work",type=Path)
    p.add_argument("--receipts",type=Path)
    p.add_argument("--strace",default="strace")
    args=p.parse_args()
    cx,cxc=args.cx.resolve(),args.cxc.resolve()
    fixtures=Path(__file__).resolve().parent/"fixtures"
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts: receipts.mkdir(parents=True,exist_ok=True)
    if args.work:args.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s26-native-increment-",dir=args.work) as tmp:
        base=Path(tmp).resolve()
        root=base/"source"
        shutil.copytree(fixtures/"s26-native-increment",root)
        module_root=base/"module"
        shutil.copytree(fixtures/"s25-native-module-batch",module_root)
        env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"}
        actions=[]
        started=time.monotonic()

        def invoke(label,project,mode,package,expected):
            begin=time.monotonic()
            trace=base/(label+".exec")
            argv=[str(cx),"--json","run","-p",package,"--offline"]
            if mode:argv.extend(["--mode",mode])
            result=subprocess.run([args.strace,"-f","-e","trace=execve,connect","-s","16384","-o",str(trace),*argv],
                                  cwd=project,env=env,text=True,capture_output=True,timeout=180)
            raw=trace.read_text()
            if receipts:
                for ext,value in (("exec",raw),("stdout",result.stdout),("stderr",result.stderr),("exit",str(result.returncode))):
                    (receipts/(label+"."+ext)).write_text(value)
            assert (result.returncode==expected if expected is not None else result.returncode!=0),(label,result)
            observed=native_trace(raw,cx,cxc,project)
            actions.append({"step":label,"elapsedSeconds":time.monotonic()-begin,
                            "compilerActions":len(observed["compiles"]),"batchActions":len(observed["batches"]),
                            "nativeLinks":len(observed["links"]),"targetRuns":len(observed["targets"]),
                            "driverQueries":observed["queries"]})
            doc=json.loads(result.stdout)
            return doc.get("data",doc),observed

        main_source=root/"app/main.cpp"
        aux_source=root/"app/aux.cpp"
        isolated=root/"support/isolated.cpp"
        sources={main_source,aux_source,isolated}
        shared=root/"app/shared.hpp"
        unique=root/"support/isolated.hpp"
        by_source={}
        prior_app=None

        def source_run(label,changed,exit_value,link):
            nonlocal by_source,prior_app
            old_objects=by_source
            old_bytes={src:Path(obj).read_bytes() for src,obj in old_objects.items()}
            old_app_bytes=prior_app.read_bytes() if prior_app else None
            report,trace=invoke(label,root,"ordinary-native","app",exit_value)
            expected_trace(trace,changed,link,1)
            inc=report["incremental"]
            expected={"schema":"cx-native-incremental/1","scope":"ordinary-native",
                      "compilerActions":len(changed),"compiledUnits":len(changed),
                      "reusedUnits":3-len(changed),"linkActions":link,"reusedLink":not bool(link),"batchActions":0,"receiptSaved":True}
            assert all(inc.get(k)==v for k,v in expected.items()),(inc,expected)
            assert report["format"]=="cx-process/1" and report["exitCode"]==exit_value
            assert report["build"]["compiled"]==len(changed) and report["build"]["cached"]==3-len(changed)
            assert report["nativePackageMode"]=="ordinary-native"
            assert len(report["units"])==3
            units={absolute(u["source"],root):u for u in report["units"]}
            assert units.keys()==sources
            by_source={src:absolute(unit["object"],root) for src,unit in units.items()}
            app=absolute(report["outputs"]["app"],root)
            assert trace["targets"]==[app] and app.is_file()
            assert all(p.is_file() and p.is_relative_to(root) for p in by_source.values()) and len(set(by_source.values()))==3
            for src,unit in units.items():
                assert unit["state"]==("compiled" if src in changed else "reused") and "nativeSafety" not in unit
                if src not in changed:
                    assert by_source[src]==old_objects[src] and by_source[src].read_bytes()==old_bytes[src]
                if src in changed and src in old_objects:
                    assert by_source[src]!=old_objects[src] and old_objects[src].read_bytes()==old_bytes[src]
                facts=unit["dependencyFacts"]
                depfile=absolute(unit["dependencyReport"],root)
                assert depfile.is_file() and json.loads(depfile.read_text())==facts
                if src in changed:
                    comp=next(r for r in trace["compiles"] if r["source"]==src)
                    assert any(a.startswith("--dependency-facts=") for a in comp["argv"])
                # Actual producer dependency identities, not a guessed lexical scan.
                assert facts["schema"]=="cxc.native-tu-dependencies.v1" and facts["scope"]=="native-tu-dependencies-v1"
                assert absolute(facts["source"],root)==src and facts["complete"] is True and facts["cacheable"] is True
                assert facts["target"]=="linux-x64" and facts["cxxEdition"]==26
                assert facts["volatileTime"] is False and facts["resourceEmbed"] is False
                assert facts["inputIdentities"]==len(facts["inputs"])
                assert facts["inputBytes"]==sum(row["bytes"] for row in facts["inputs"])
                for row in facts["inputs"]:
                    actual=absolute(row["path"],root)
                    assert row["bytes"]==actual.stat().st_size
                    assert row["device"]==actual.stat().st_dev and row["inode"]==actual.stat().st_ino
                deps={absolute(row["path"],root) for row in facts["inputs"]}
                header=shared if src in (main_source,aux_source) else unique
                assert {p for p in deps if p.is_relative_to(root)}=={src,header}
                assert any(absolute(row["path"],root)==header and row["opened"] is True for row in facts["includeProbes"])
            if prior_app and not link:
                assert app==prior_app and app.read_bytes()==old_app_bytes
            if prior_app and link:
                assert app!=prior_app and prior_app.read_bytes()==old_app_bytes
            link_proof=report["build"]["linkDetails"]["app"]["nativeLink"]
            image=accepted_link_facts(link_proof,app.read_bytes(),1,0)
            sdk_link_proof(link_proof,cxc.parent.parent,0)
            prior_app=app
            if receipts:
                for src,obj in by_source.items():shutil.copyfile(obj,receipts/(label+"-"+src.stem+".o"))
                shutil.copyfile(app,receipts/(label+"-increment"))
            return {"incremental":inc,"units":report["units"],"image":image,"exit":exit_value}

        source_cases={}
        source_cases["cold"]=source_run("source-cold",sources,42,1)
        source_cases["unchanged"]=source_run("source-unchanged",set(),42,0)
        same_size_time_edit(main_source,b"== 42",b"== 41")
        source_cases["main-same-size-time"]=source_run("main-same-size-time",{main_source},17,1)
        same_size_time_edit(shared,b"42",b"41")
        source_cases["shared-header"]=source_run("shared-header",{main_source,aux_source},42,1)
        same_size_time_edit(root/"unrelated.hpp",b"19",b"20")
        (root/"unrelated.txt").write_text("irrelevant text changed\n")
        source_cases["unrelated"]=source_run("unrelated",set(),42,0)
        original=main_source.read_bytes()
        saved={obj:obj.read_bytes() for obj in [*by_source.values(),prior_app]}
        main_source.write_text("int main() { return missing_value(); }\n")
        error,trace=invoke("ordinary-rejected",root,"ordinary-native","app",None)
        expected_trace(trace,{main_source},0,0)
        assert "undeclared function name" in json.dumps(error) and "app/main.cpp" in json.dumps(error)
        assert not error.get("outputs") and all(p.read_bytes()==value for p,value in saved.items())
        assert all(not r["object"].exists() for r in trace["compiles"])
        main_source.write_bytes(original)
        source_cases["ordinary-restored"]=source_run("ordinary-restored",set(),42,0)

        strict_source=root/"strict-check/main.cpp"
        def strict_run(label):
            report,trace=invoke(label,root,None,"strict-check",42)
            expected_trace(trace,{strict_source},1,1,strict=True)
            assert report["exitCode"]==42
            assert report["build"]["compiled"]==1 and report["build"]["cached"]==0
            obj=trace["compiles"][0]["object"]
            assert obj.is_file()
            policy,summary,diagnostics=safety_report(Path(str(obj)+".native-safety.jsonl"))
            assert policy_ok(policy,summary) and not diagnostics and summary["objectBytes"]==obj.stat().st_size
            # Strict output is fresh and only accepted native safety, never
            # authorized by an ordinary reuse receipt.
            return trace
        strict_good=strict_run("strict-good")
        strict_run("strict-unchanged-fresh")
        old_strict=strict_good["targets"][0].read_bytes()
        strict_original=strict_source.read_bytes()
        strict_source.write_text("int main() { int value; return value; }\n")
        strict_bad,trace=invoke("strict-rejected",root,None,"strict-check",None)
        expected_trace(trace,{strict_source},0,0,strict=True)
        assert "CXN1003" in json.dumps(strict_bad) and "strict-check/main.cpp" in json.dumps(strict_bad)
        assert strict_good["targets"][0].read_bytes()==old_strict
        strict_source.write_bytes(strict_original)
        strict_run("strict-restored")

        alpha=module_root/"alpha/provider.cppm"
        beta=module_root/"beta/provider.cppm"
        importer=module_root/"app/main.cpp"
        module_sources={alpha,beta,importer}
        module_previous={}
        module_app=None

        def module_run(label,changed,exit_value,link,cold=False,public_changed=None):
            nonlocal module_previous,module_app
            previous=module_previous
            old={src:info["object"].read_bytes() for src,info in previous.items()}
            old_bmis={src:info["bmi"].read_bytes() for src,info in previous.items() if "bmi" in info}
            old_app=module_app.read_bytes() if module_app else None
            report,trace=invoke(label,module_root,"ordinary-module","app",exit_value)
            observed_link=len(trace["links"])
            if link is None:link=observed_link
            if cold:
                expected_trace(trace,set(),link,1,batches=1)
            else:
                assert len(trace["compiles"])==len(changed) and {r["source"] for r in trace["compiles"]}==changed
                assert all(r["strict"] is (r["source"]!=importer) for r in trace["compiles"])
                assert len(trace["links"])==link and len(trace["targets"])==1 and not trace["batches"]
            inc=report["incremental"]
            expected={"schema":"cx-native-incremental/1","scope":"ordinary-module",
                      "compilerActions":1 if cold else len(changed),"compiledUnits":len(changed),
                      "reusedUnits":3-len(changed),"linkActions":link,"reusedLink":not bool(link),"batchActions":int(cold),"receiptSaved":True}
            assert all(inc.get(k)==v for k,v in expected.items()),(inc,expected)
            assert ("nativeModuleBatch" in report) is cold
            assert report["moduleImportMode"]=="ordinary-native" and report["exitCode"]==exit_value
            assert report["build"]["compiled"]==len(changed) and report["build"]["cached"]==3-len(changed)
            units={absolute(u["source"],module_root):u for u in report["units"]}
            assert units.keys()==module_sources and len(report["units"])==3
            outputs=report["outputs"]
            providers={}
            module_previous={}
            for src,u in units.items():
                assert u["state"]==("compiled" if src in changed else "reused"),u
                obj=absolute(u["object"],module_root)
                assert obj.is_file() and obj.is_relative_to(module_root)
                module_previous[src]={"object":obj}
                if src in (alpha,beta):
                    name="sample_alpha" if src==alpha else "sample_beta"
                    bmi=absolute(outputs["providerBmis"][name],module_root)
                    assert bmi.is_file() and obj==absolute(outputs["providerObjects"][name],module_root)
                    decoded=read_bmi(bmi.read_bytes())
                    assert decoded["module"]==name and decoded["exportedFunctions"]==1
                    assert decoded["exportRecords"][0]["parameterTypes"]==["i32"]
                    module_previous[src]["bmi"]=bmi
                    module_previous[src]["decoded"]=decoded
                    module_previous[src]["publicInterface"]=u["publicInterface"]
                    assert policy_ok(u["nativeSafety"]["policy"],u["nativeSafety"]["summary"])
                    assert u["nativeSafety"]["summary"]["objectBytes"]==obj.stat().st_size
                    providers[name]={"object":obj,"bmi":bmi}
                else:
                    assert obj==absolute(outputs["importerObject"],module_root)
                    assert "nativeSafety" not in u
                if src not in changed:
                    assert obj==previous[src]["object"] and obj.read_bytes()==old[src]
                    if src in (alpha,beta):
                        assert bmi==previous[src]["bmi"] and bmi.read_bytes()==old_bmis[src]
                elif src in previous:
                    assert obj!=previous[src]["object"] and previous[src]["object"].read_bytes()==old[src]
            if public_changed is not None:
                assert (previous[alpha]["publicInterface"]!=module_previous[alpha]["publicInterface"]) is public_changed
                old_alpha=previous[alpha]["decoded"]["exportRecords"][0]
                new_alpha=module_previous[alpha]["decoded"]["exportRecords"][0]
                assert (old_alpha!=new_alpha) is public_changed
            if label=="module-restored":
                # Public metadata may change without changing any linkable
                # object bytes. Only real byte changes need a new link.
                assert link==int(any(info["object"].read_bytes()!=old[src] for src,info in module_previous.items()))
            if label=="module-private-body":
                assert module_previous[alpha]["object"].read_bytes()!=old[alpha]
                assert module_previous[alpha]["bmi"].read_bytes()==old_bmis[alpha]
            importer_proof=report["nativeModuleImport"]
            assert importer_proof["accepted"] is True and importer_proof["safety"]=="ordinary-native"
            assert importer_proof["bodySafety"]=="unproved" and importer_proof["importedCalls"]==4
            calls=importer_identity(module_previous[importer]["object"],providers)
            app=absolute(outputs["app"],module_root)
            assert trace["targets"]==[app] and app.is_file()
            if module_app:
                if link:assert app!=module_app and module_app.read_bytes()==old_app
                else:assert app==module_app and app.read_bytes()==old_app
            proof=report["build"]["linkDetails"]["app"]["nativeLink"]
            image=accepted_link_facts(proof,app.read_bytes(),1,0)
            sdk_link_proof(proof,cxc.parent.parent,0)
            module_app=app
            if receipts:
                for src,info in module_previous.items():
                    label_name=src.parent.name
                    shutil.copyfile(info["object"],receipts/(label+"-"+label_name+".o"))
                    if "bmi" in info:shutil.copyfile(info["bmi"],receipts/(label+"-"+label_name+".bmi"))
                shutil.copyfile(app,receipts/(label+"-consumer"))
            return {"incremental":inc,"units":report["units"],"image":image,"calls":calls,"exit":exit_value,
                    "importerProof":importer_proof}

        module_cases={}
        module_cases["cold"]=module_run("module-cold",module_sources,42,1,cold=True)
        module_cases["unchanged"]=module_run("module-unchanged",set(),42,0)
        alpha_original=same_size_time_edit(alpha,b"return 19;",b"return 18;")
        module_cases["private-body"]=module_run("module-private-body",{alpha},1,1,public_changed=False)
        alpha.write_bytes(alpha.read_bytes().replace(b"alpha_choose(int input) noexcept",b"alpha_choose(int input)").replace(b"return 18;",b"return 19;"))
        module_cases["public-interface"]=module_run("module-public-interface",{alpha,importer},42,1,public_changed=True)
        alpha.write_bytes(alpha_original)
        module_cases["restored"]=module_run("module-restored",{alpha,importer},42,None,public_changed=True)
        # Changed provider cannot borrow the previous source Strict proof.
        prior_module={info["object"]:info["object"].read_bytes() for info in module_previous.values()}
        prior_module.update({info["bmi"]:info["bmi"].read_bytes() for info in module_previous.values() if "bmi" in info})
        prior_module[module_app]=module_app.read_bytes()
        alpha.write_bytes(alpha_original.replace(b"return alpha_private(input);",b"int value; return value;"))
        module_bad,trace=invoke("module-provider-unsafe",module_root,"ordinary-module","app",None)
        expected_trace(trace,{alpha},0,0,strict=True)
        assert "CXN1003" in json.dumps(module_bad) and "alpha/provider.cppm" in json.dumps(module_bad)
        assert not module_bad.get("outputs") and all(p.read_bytes()==value for p,value in prior_module.items())
        alpha.write_bytes(alpha_original)
        module_cases["unsafe-restored"]=module_run("module-unsafe-restored",set(),42,0)

        result={"sourceCases":source_cases,"moduleCases":module_cases,"ordinaryRefusal":error,"strictRefusal":strict_bad,"moduleRefusal":module_bad,
                "elapsedSeconds":time.monotonic()-started,"observedWork":{"steps":actions,
                **{k:sum(row[k] for row in actions) for k in
                   ("compilerActions","batchActions","nativeLinks","targetRuns","driverQueries")}}}
        if receipts:(receipts/"observation.json").write_text(json.dumps(result,indent=2))
        print(json.dumps(result,ensure_ascii=False))


if __name__=="__main__":main()
