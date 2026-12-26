#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual source-only built-in Cpp2 CX Strict and ordinary incremental routes."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import exec_receipts,absolute,flag_path,safety_report


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",required=True,type=Path)
    p.add_argument("--cxc",required=True,type=Path)
    p.add_argument("--old-cxc",required=True,type=Path)
    p.add_argument("--work",required=True,type=Path)
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    remaining=p.add_mutually_exclusive_group()
    remaining.add_argument("--remaining-only",action="store_true",
                   help="repeat necessary fresh Strict setup, skip already-observed CLI/SDK controls")
    remaining.add_argument("--ordinary-recovery-only",action="store_true",
                   help="repeat only ordinary cold/edit setup and failed transaction/recovery")
    a=p.parse_args()
    cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True);old=a.old_cxc.resolve(strict=True)
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve();observations=[]
    with tempfile.TemporaryDirectory(prefix="s39-cpp2-cx-",dir=a.work) as td:
        root=Path(td).resolve()
        def invoke(label,driver,cwd,args,expect):
            trace=receipts/(label+".trace");before=time.monotonic_ns()
            r=subprocess.run([a.strace,"-f","-s","32768","-e","trace=execve,connect",
                 "-o",str(trace),str(cx),*args,"--json"],cwd=cwd,
                 env={**os.environ,"CX_CXC":str(driver),"NO_COLOR":"1","LC_ALL":"C"},
                 capture_output=True,text=True,timeout=180)
            (receipts/(label+".stdout")).write_text(r.stdout);(receipts/(label+".stderr")).write_text(r.stderr)
            assert r.returncode==expect if expect is not None else r.returncode!=0,(label,r.returncode,r.stdout,r.stderr)
            raw=trace.read_text();rows=exec_receipts(raw);assert rows
            compiles=[];links=[];queries=[];targets=[]
            for row in rows:
                exe=absolute(row["exe"],cwd);argv=row["argv"]
                if exe==cx:continue
                if exe==driver:
                    if "-c" in argv:
                        assert "--backend=native" in argv and "--compile-device=cpu" in argv
                        compiles.append(row)
                    elif "--linker=cxclinker" in argv:
                        assert "--backend=native" in argv
                        links.append(row)
                    else:
                        assert "--version" in argv or "sdk" in argv,row
                        queries.append(row)
                else:
                    assert exe.is_relative_to(cwd) and "/.cx/" in str(exe),row
                    targets.append(exe)
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in raw.splitlines())
            observations.append({"step":label,"exit":r.returncode,"elapsedNs":time.monotonic_ns()-before,
                "cxExecutions":sum(absolute(row["exe"],cwd)==cx for row in rows),"queries":len(queries),
                "compileActions":len(compiles),"linkActions":len(links),"targetRuns":len(targets)})
            return r,compiles,links,targets,queries
        def doc(r):
            result=json.loads(r.stdout)
            return result.get("data",result)
        def manifest(directory,name,sources):
            directory.mkdir()
            (directory/"cx.toml").write_text('[package]\nname="'+name+'"\nversion="1.0.0"\ncpp=26\n'
                '[native]\nkind="app"\nmodules=false\noutput="'+name+'"\nsources='+json.dumps(sources)+'\n')
        def action_source(row,cwd):
            argv=row["argv"];return absolute(argv[argv.index("-c")+1],cwd)
        def cpp2_action(row,cwd,source,strict):
            argv=row["argv"]
            assert action_source(row,cwd)==source and "-x" not in argv
            assert ("--strict" in argv)==strict
            assert sum(x.startswith("--cpp2-facts=") for x in argv)==1
            assert sum(x.startswith("--dependency-facts=") for x in argv)==1
            return flag_path(argv,"-o",cwd)
        def cpp2_facts(facts,deps,source,obj,strict):
            assert facts["schema"]=="cxc.native-cpp2.v1" and facts["scope"]=="native-cpp2-scalar-v1"
            assert facts["accepted"] is True and facts["strict"]==strict
            assert Path(facts["source"]).resolve()==source and facts["sourceBytes"]==source.stat().st_size
            assert facts["objectBytes"]==obj.stat().st_size and facts["cxxEdition"]==26
            assert facts["tokens"]>0 and facts["functions"]>0 and facts["exactMappedTokens"]<=facts["tokens"]
            assert facts["mappedCopiedBytes"]+facts["mappedAnchoredBytes"]+facts["unmappedBytes"]==facts["generatedBytes"]
            assert deps["schema"]=="cxc.native-tu-dependencies.v1" and deps["accepted"] and deps["complete"] and deps["cacheable"]
            assert deps["source"]==str(source) and deps["inputBytes"]==source.stat().st_size and deps["inputIdentities"]==1
            assert deps["inputs"][0]["path"]==str(source) and deps["inputs"][0]["bytes"]==source.stat().st_size
            assert len(deps["inputs"])==1 and deps["probeAttempts"]==0 and not deps["includeProbes"]
            assert deps["objectBytes"]==facts["objectBytes"]
        def strict_result(label,r,compiles,links,targets,cwd,source):
            assert len(compiles)==len(links)==len(targets)==1
            obj=cpp2_action(compiles[0],cwd,source,True)
            facts_path=Path(str(obj)+".native-cpp2.json")
            deps_path=Path(str(obj)+".native-cpp2-dependencies.json")
            safe_path=Path(str(obj)+".native-safety.jsonl")
            facts=json.loads(facts_path.read_text());deps=json.loads(deps_path.read_text())
            cpp2_facts(facts,deps,source,obj,True)
            assert Path(facts["object"])==obj and Path(deps["object"])==obj
            policy,summary,diagnostics=safety_report(safe_path)
            assert policy["frontend"]=="CXCfronted" and summary["accepted"] and not diagnostics
            assert summary["unsafe"]==summary["errors"]==0 and summary["objectBytes"]==obj.stat().st_size
            data=doc(r);assert data["exitCode"] in (42,43) and data["build"]["compiled"]==1 and data["build"]["cached"]==0
            assert data["compiler"]["nativeSdk"]["capabilities"]["cpp2FrontendScope"]=="native-cpp2-scalar-v1"
            [detail]=data["build"]["linkDetails"].values()
            assert detail["nativeLink"]["proof"]["validatedImage"] and detail["nativeLink"]["proof"]["executableBytes"]==targets[0].stat().st_size
            for path in (facts_path,deps_path,safe_path):
                (receipts/(label+"-"+path.name)).write_bytes(path.read_bytes())
            return {"cpp2":facts,"dependencies":deps,"safety":summary,"run":data}
        initial=recovery=None
        if not a.ordinary_recovery_only:
            strict=root/"strict";manifest(strict,"cpp2strict",["main.cpp2"])
            original='pick: (x: int) -> int = { if (x == 7) { return 42; } return 17; }\nmain: () -> int = { result: int = pick(7); return result; }\n'
            main2=strict/"main.cpp2";main2.write_text(original)
            r,c,l,t,q=invoke("strict-initial",cxc,strict,["run","--offline"],42)
            initial=strict_result("strict-initial",r,c,l,t,strict,main2)
            assert initial["cpp2"]["functions"]==2 and initial["cpp2"]["parameters"]==1
            prior_strict_app=Path(initial["run"]["executable"])
            prior_strict_bytes=prior_strict_app.read_bytes()
            if not a.remaining_only:
                r,c,l,t,q=invoke("previous-sdk-refused",old,strict,["run","--offline"],None)
                assert not c and not l and not t and "native-cpp2-scalar-v1" in r.stdout+r.stderr
                r,c,l,t,q=invoke("syntax-only-refused",cxc,strict,["check","--offline"],None)
                assert not c and not l and not t and "syntax-only" in r.stdout+r.stderr
                r,c,l,t,q=invoke("removed-cppfront-command",cxc,strict,["tool","cppfront","info"],None)
                assert not c and not l and not t and not q
                legacy=root/"legacy";manifest(legacy,"legacycpp2",["main.cpp2"])
                (legacy/"main.cpp2").write_text(original)
                with (legacy/"cx.toml").open("a") as f:f.write('\n[cppfront]\nmode="pure"\n')
                r,c,l,t,q=invoke("legacy-manifest-refused",cxc,legacy,["run","--offline"],None)
                assert not c and not l and not t and "cppfront" in r.stdout+r.stderr
            malformed=original.replace("return result;","return @;")
            main2.write_text(malformed)
            r,c,l,t,q=invoke("strict-malformed",cxc,strict,["run","--offline"],None)
            assert len(c)==1 and not l and not t
            failed_obj=cpp2_action(c[0],strict,main2,True)
            assert not failed_obj.exists() and not Path(str(failed_obj)+".native-cpp2.json").exists()
            assert f"main.cpp2:2:{malformed.splitlines()[1].index('@')+1}" in r.stdout+r.stderr
            assert prior_strict_app.read_bytes()==prior_strict_bytes
            changed=original.replace("return 42;","return 43;")
            main2.write_text(changed)
            r,c,l,t,q=invoke("strict-recovered",cxc,strict,["run","--offline"],43)
            recovery=strict_result("strict-recovered",r,c,l,t,strict,main2)
    
        ordinary=root/"ordinary";manifest(ordinary,"cpp2ordinary",["answer.cpp2","main.cpp"])
        provider=ordinary/"answer.cpp2";consumer=ordinary/"main.cpp"
        before="answer: () -> int = { return 42; }\n"
        after=before.replace("42","43")
        provider.write_text(before);consumer.write_text("int answer();\nint main(){return answer();}\n")
        def ordinary_run(label,expect,compiled,reused,links_expected):
            r,c,l,t,q=invoke(label,cxc,ordinary,["run","--mode","ordinary-native","--offline"],expect)
            assert len(c)==compiled and len(l)==links_expected and len(t)==1
            data=doc(r);inc=data["incremental"]
            assert data["nativePackageMode"]=="ordinary-native" and data["exitCode"]==expect
            assert inc["compilerActions"]==inc["compiledUnits"]==compiled and inc["reusedUnits"]==reused
            assert inc["linkActions"]==links_expected and inc["reusedLink"]==(links_expected==0)
            units={Path(u["source"]):u for u in data["units"]}
            assert set(units)=={provider,consumer}
            unit=units[provider]
            cpp2_facts(unit["nativeCpp2"],unit["dependencyFacts"],provider,Path(unit["object"]),False)
            assert unit["language"]=="cpp2" and "nativeSafety" not in unit
            assert "nativeCpp2" not in units[consumer]
            for row in c:
                s=action_source(row,ordinary)
                if s==provider:cpp2_action(row,ordinary,provider,False)
                else:assert s==consumer and not any(x.startswith("--cpp2-facts=") for x in row["argv"])
            return data,c
        cold,c=ordinary_run("ordinary-cold",42,2,0,1)
        warm=None
        if not a.ordinary_recovery_only:
            warm,c=ordinary_run("ordinary-warm",42,0,2,0)
        previous=provider.stat();provider.write_text(after)
        os.utime(provider,ns=(previous.st_atime_ns,previous.st_mtime_ns))
        assert provider.stat().st_size==previous.st_size and provider.stat().st_mtime_ns==previous.st_mtime_ns
        edit,c=ordinary_run("ordinary-same-time-edit",43,1,1,1)
        assert action_source(c[0],ordinary)==provider
        app=Path(edit["executable"]);assert app.is_file()
        previous_app=app.read_bytes()
        before_fail=provider.stat()
        bad_provider=after.replace("43","@")
        provider.write_text(bad_provider)
        r,c,l,t,q=invoke("ordinary-malformed",cxc,ordinary,["run","--mode","ordinary-native","--offline"],None)
        assert len(c)==1 and action_source(c[0],ordinary)==provider and not l and not t
        error=doc(r)
        assert error["diagnosticSchema"]=="cx.diagnostics.v1" and error["exitCode"]==1
        [finding]=error["diagnostics"]
        assert finding["source"]==str(provider) and finding["line"]==1
        assert finding["column"]==finding["byteColumn"]==bad_provider.index('@')+1
        assert finding["severity"]=="error" and finding["stage"]=="compile"
        assert finding["message"]=="unsupported Cpp2 source token"
        schedule=error["safety"]["nativeSchedule"]
        assert schedule["status"]=="failed" and schedule["failed"]==1 and schedule["skipped"]==1
        assert app.read_bytes()==previous_app
        provider.write_text(after);os.utime(provider,ns=(before_fail.st_atime_ns,before_fail.st_mtime_ns))
        restored,c=ordinary_run("ordinary-restored",43,0,2,0)
        print(json.dumps({"strictInitial":initial,"strictRecovery":recovery,"ordinaryCold":cold,
            "ordinaryWarm":warm,"ordinaryEdit":edit,"ordinaryRestored":restored,"observations":observations}))

if __name__=="__main__":main()
