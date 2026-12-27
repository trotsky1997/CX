#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One ordinary Native compile-only probe of an original required CX formatter TU."""
import argparse,json,os,re,shutil,subprocess,time,tomllib
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--plan-observation",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    p.add_argument("--unit",choices=("module-imports","cpp-layout","cpp-lexer","fmt-core","json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"),default="module-imports")
    p.add_argument("--core-observation",type=Path)
    p.add_argument("--lexer-observation",type=Path)
    a=p.parse_args()
    source=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True)
    sdk=driver.parent.parent
    package="cx"
    stem={"module-imports":"cxfmt_module_imports","cpp-layout":"cxfmt_cpp","cpp-lexer":"cxfmt_lexer","fmt-core":"cxfmt","json-layout":"cxfmt_json_layout","cpp-contract-layout":"cxfmt_cpp_contract_layout","initializer-layout":"cxfmt_initializer_layout","preprocessor-layout":"cxfmt_preprocessor_layout","include-sort":"cxfmt_includes"}[a.unit]
    relative="src/"+stem+".cpp"
    src=source/relative;manifest_path=source/"packages"/package/"cx.toml"
    assert src.is_file()
    if a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
        # Real immutable CP84 accepted original core proof; no link or
        # assumption of mixed-SDK ABI compatibility.
        assert src.stat().st_size=={"json-layout":9730,"cpp-contract-layout":11780,"initializer-layout":8727,"preprocessor-layout":6416,"include-sort":5059}[a.unit] and a.core_observation
        core_receipt=a.core_observation.resolve(strict=True)
        core=json.loads(core_receipt.read_text())
        assert core["scope"]=="original-cxfmt-core-ordinary-single-action-only" and core["exitCode"]==0
        assert core["action"]["source"]==str(source/"src/cxfmt.cpp")
        assert core["typedSafety"]=="ordinary-native" and core["nativeCompiles"]==1 and core["nativeLinks"]==0
        assert (core_receipt.parent/"cxfmt.o").stat().st_size==core["objectBytes"]==190912
        expected_provider={
            "json-layout":"_ZN2cx3fmt6detail11layout_jsonESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "cpp-contract-layout":"_ZN2cx3fmt6detail20layout_cpp_contractsERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "initializer-layout":"_ZN2cx3fmt6detail19layout_initializersERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "preprocessor-layout":"_ZN2cx3fmt24plan_preprocessor_layoutESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleESt8optionalINS0_9ByteRangeEE",
            "include-sort":"_ZN2cx3fmt17plan_include_sortESt17basic_string_viewIcSt11char_traitsIcEESt8optionalINS0_9ByteRangeEE"}[a.unit]
        assert expected_provider in core["physicalImports"]
        expected_core={
            "_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj",
            "_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"}
        assert {row[-1] for row in core["physicalCoreDefinitions"].values()}==expected_core
        expected_project=expected_core if a.unit=="json-layout" else {core["physicalCoreDefinitions"]["indentation"][-1]}
        if a.unit in ("preprocessor-layout","include-sort"):
            assert a.lexer_observation
            lexer_receipt=a.lexer_observation.resolve(strict=True)
            lexer=json.loads(lexer_receipt.read_text())
            assert lexer["scope"]=="original-cxfmt-cpp-lexer-ordinary-single-action-only" and lexer["exitCode"]==0
            assert lexer["action"]["source"]==str(source/"src/cxfmt_lexer.cpp")
            assert lexer["typedSafety"]=="ordinary-native" and lexer["nativeCompiles"]==1 and lexer["nativeLinks"]==0
            assert (lexer_receipt.parent/"cxfmt_lexer.o").stat().st_size==lexer["objectBytes"]==115136
            named=lexer["physicalLexCppDefinition"]
            assert named[3:5]==["FUNC","GLOBAL"] and named[6]!="UND"
            assert named[-1]=="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
            expected_project={named[-1]}
    manifest=tomllib.loads(manifest_path.read_text())
    assert manifest["package"]["name"]==package and manifest["package"]["cpp"]==29
    assert manifest["native"]["sources"].count(relative)==1
    observation=json.loads(a.plan_observation.read_text());inventory=observation["sourceInventory"]
    assert inventory["complete"] and inventory["kind"]=="canonical-cx-package-plan"
    assert observation["sourceRoot"]==str(source)
    assert len(inventory["actions"])==938
    actions=[row for row in inventory["actions"] if row["id"]=="tu/"+package+"/"+relative]
    assert len(actions)==1 and actions[0]["target"]==package and actions[0]["source"]==str(src) and actions[0]["present"]
    raw_plan=a.plan_observation.resolve().parent/"cx-plan.stdout"
    plan=json.loads(raw_plan.read_text())
    assert plan["target"]=="linux-x64" and plan["profile"]=="dev"
    prior=plan["packages"][package]["config"]
    assert prior["cpp"]==29 and relative in prior["native"]["sources"]
    common=manifest["native"]["common"];original_common=prior["native"]["common"]
    # The earlier completed owned-vendor include migration is the only
    # allowed root-role difference; no ambient include directories.
    assert common["includes"]==original_common["includes"]+original_common["systemIncludes"]
    assert common["defines"]==original_common["defines"] and common["flags"]==original_common["flags"]
    assert "system-includes" not in common
    assert manifest["native"]["target"]["linux-x64"]==prior["native"]["target"]["linux-x64"]=={"link":["-lcrypto"]}
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    obj=out/(stem+".o");diag=out/"unit.diagnostic.json"
    typed=out/"unit.typed.json";dep=out/"unit.dependencies.json";trace=out/"unit.trace"
    argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
          "-std=c++29","-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}",
          "-O0","-fdiagnostics-color=never","-ffreestanding","--sdk-component=freestanding-runtime"]
    for item in common["includes"]:argv+=["-I",source/item]
    argv+=common["flags"]
    for item in common["defines"]:argv+=["-D",item]
    argv += [f"--diagnostic-facts={diag}",f"--typed-facts={typed}",f"--dependency-facts={dep}","-c",src,"-o",obj]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    t=time.monotonic_ns()
    proc=subprocess.run([str(tracer),"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],
        cwd=source,env=env,capture_output=True,timeout=120)
    elapsed=time.monotonic_ns()-t
    (out/"unit.stdout").write_bytes(proc.stdout);(out/"unit.stderr").write_bytes(proc.stderr)
    raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
    detail={"schema":"cx-native-required-tu-frontier/1","scope":{"module-imports":"original-cxfmt-module-imports-ordinary-single-action-only","cpp-layout":"original-cxfmt-cpp-layout-ordinary-single-action-only","cpp-lexer":"original-cxfmt-cpp-lexer-ordinary-single-action-only","fmt-core":"original-cxfmt-core-ordinary-single-action-only","json-layout":"original-cxfmt-json-layout-ordinary-single-action-only","cpp-contract-layout":"original-cxfmt-cpp-contract-layout-ordinary-single-action-only","initializer-layout":"original-cxfmt-initializer-layout-ordinary-single-action-only","preprocessor-layout":"original-cxfmt-preprocessor-layout-ordinary-single-action-only","include-sort":"original-cxfmt-include-sort-ordinary-single-action-only"}[a.unit],
        "action":actions[0],"sourceBytes":src.stat().st_size,"manifest":str(manifest_path),"canonicalPlan":str(raw_plan),
        "manifestCommon":common,"originalPlanCommon":original_common,"planProfile":plan["profile"],
        "planObservation":str(a.plan_observation.resolve()),"requires":manifest.get("requires",{}),
        "argv":list(map(str,argv)),"exitCode":proc.returncode,"elapsedNs":elapsed,"executed":executed,
        "objectExists":obj.exists(),"nativeCompileRequests":1,"nativeCompiles":int(diag.is_file() or obj.exists()),
        "nativeLinks":0,"targetInvoked":False,"strict":False,"fullProductAccepted":False}
    if a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):detail["retainedCoreObservation"]=str(core_receipt)
    if a.unit in ("preprocessor-layout","include-sort"):detail["retainedLexerObservation"]=str(lexer_receipt)
    if diag.is_file():detail["diagnostics"]=json.loads(diag.read_text())
    if typed.is_file():detail["typedAccepted"]=json.loads(typed.read_text()).get("accepted")
    if dep.is_file():detail["dependencyAccepted"]=json.loads(dep.read_text()).get("accepted")
    def save():(out/"observation.json").write_text(json.dumps(detail,indent=2)+"\n")
    save()
    assert executed==[str(driver)] and "execveat(" not in raw and "connect(" not in raw
    if proc.returncode!=0:
        assert proc.returncode in (1,2) and not obj.exists(),detail
        if diag.is_file():assert detail["diagnostics"]["accepted"] is False
        else:assert proc.returncode==2 and proc.stderr.strip(),detail
        assert detail.get("typedAccepted") is not True and detail.get("dependencyAccepted") is not True
    else:
        assert obj.is_file() and obj.read_bytes().startswith(bytes([127])+b"ELF")
        d=json.loads(dep.read_text());t=json.loads(typed.read_text())
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert t["accepted"] and t["safety"]=="ordinary-native"
        inputs={Path(x["path"]).resolve() for x in d["inputs"]}
        # Check exact real source and local dependency chain, not an isolated
        # substitute. Standard wrappers come from the actual selected SDK.
        own={src.resolve(),(source/"src/cxfmt_internal.hpp").resolve(),(source/"src/cxfmt.hpp").resolve()}
        if a.unit=="module-imports":own.add((source/"src/cxfmt_module_imports.hpp").resolve())
        if a.unit=="json-layout":own.add((source/"src/cxfmt_json_layout.hpp").resolve())
        if a.unit=="cpp-contract-layout":own.add((source/"src/cxfmt_cpp_contract_layout.hpp").resolve())
        if a.unit=="initializer-layout":own.add((source/"src/cxfmt_initializer_layout.hpp").resolve())
        if a.unit=="preprocessor-layout":own.add((source/"src/cxfmt_preprocessor_layout.hpp").resolve())
        if a.unit=="include-sort":own.add((source/"src/cxfmt_includes.hpp").resolve())
        assert own<=inputs
        detail.update(objectBytes=obj.stat().st_size,dependencyInputs=len(d["inputs"]),typedSafety=t["safety"])
        save()
        if a.unit in ("cpp-layout","cpp-lexer","fmt-core","json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
            # A read-only physical inventory after acceptance; not another compiler action.
            physical=subprocess.run(["readelf","-W","-s","-r",str(obj)],capture_output=True,timeout=30)
            (out/"unit.readelf").write_bytes(physical.stdout);(out/"unit.readelf.stderr").write_bytes(physical.stderr)
            assert physical.returncode==0
            imports=[line.split()[-1] for line in physical.stdout.decode().splitlines() if len(line.split())>=8 and line.split()[6]=="UND"]
            detail["physicalImports"]=sorted(set(imports));save()
            if a.unit=="cpp-lexer":
                # Exact real lex_cpp definition demanded by the retained
                # CP66 original layout physical import, not a mock provider.
                symbol="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                definitions=[row for row in rows if len(row)>=8 and row[-1]==symbol and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                assert len(definitions)==1 and symbol not in detail["physicalImports"],definitions
                detail["physicalLexCppDefinition"]=definitions[0];save()
            if a.unit=="fmt-core":
                # Exact actual imports from retained CP66 layout and CP71
                # lexer. The genuine original owner must export both.
                required={
                    "indentation":"_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj",
                    "diagnostic":"_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"}
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                definitions={}
                for name,symbol in required.items():
                    matches=[row for row in rows if len(row)>=8 and row[-1]==symbol and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                    assert len(matches)==1 and symbol not in detail["physicalImports"],(name,matches)
                    definitions[name]=matches[0]
                detail["physicalCoreDefinitions"]=definitions;save()
            if a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                matches=[row for row in rows if len(row)>=8 and row[-1]==expected_provider and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                actual_project={symbol for symbol in detail["physicalImports"] if symbol.startswith("_ZN2cx3fmt")}
                key={"json-layout":"physicalJsonLayoutDefinitions","cpp-contract-layout":"physicalCppContractDefinitions","initializer-layout":"physicalInitializerDefinitions","preprocessor-layout":"physicalPreprocessorDefinitions","include-sort":"physicalIncludeSortDefinitions"}[a.unit]
                detail[key]=matches
                detail["physicalProjectImports"]=sorted(actual_project);save()
                assert len(matches)==1 and expected_provider not in detail["physicalImports"],matches
                assert actual_project==expected_project,(actual_project,expected_project)
    print(json.dumps(detail))
if __name__=="__main__":main()
