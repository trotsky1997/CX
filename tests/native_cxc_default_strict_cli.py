#!/usr/bin/env python3
"""True native-scoped Strict application: accepted reports, actual execution, refusal."""
import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path

p=argparse.ArgumentParser()
p.add_argument("--cx",type=Path,required=True)
p.add_argument("--cxc",type=Path,required=True)
p.add_argument("--work",type=Path)
p.add_argument("--strace",default="strace")
p.add_argument("--hosted-cxc",type=Path)
p.add_argument("--previous-native-cxc",type=Path)
a=p.parse_args()
cx=a.cx.resolve();cxc=a.cxc.resolve()
env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1"}
manifest="""[package]
name = "native-scalar-profile"
version = "0.1.0"
cpp = 26
[toolchain]
compiler = "cxc"
[native]
kind = "app"
modules = false
output = "native-scalar-profile"
sources = ["main.cpp"]
"""
with tempfile.TemporaryDirectory(prefix="native-strict-profile-",dir=a.work) as tmp:
    root=Path(tmp)
    def project(label,source):
        d=root/label;d.mkdir()
        (d/"cx.toml").write_text(manifest)
        (d/"main.cpp").write_text(source)
        return d
    def call(d,*args,trace,check=True):
        command=[str(cx),*args]
        output=d/trace
        return subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(output),*command],
                              cwd=d,env=env,text=True,capture_output=True,timeout=180,check=check)
    def verify_trace(d,name,linked):
        records=[row for row in (d/name).read_text().splitlines()
                 if 'execve(' in row and re.search(r'= 0$',row)]
        for row in records:
            executable=Path(re.search(r'execve\("([^"]+)"',row).group(1)).name
            assert not re.search(r"(?:^|-)(?:cc1plus|cc1|clang(?:\+\+)?|g\+\+)(?:$|[-0-9])",executable),row
            assert "-print-search-dirs" not in row and "--dependency-file=" not in row,row
            if f'execve("{cxc}"' in row and '"sdk", "inspect"' not in row:
                assert '"--backend=native"' in row,row
        discovery=[row for row in records if f'execve("{cxc}"' in row and '"sdk", "inspect"' in row]
        assert len(discovery)==1 and '"--root"' in discovery[0] and str(cxc.parent.parent) in discovery[0] and '"--target", "linux-x64"' in discovery[0],records
        actual=[row for row in records if f'execve("{cxc}"' in row and '"-c"' in row]
        assert len(actual)==1 and '"--strict"' in actual[0] and "--safety-report=" in actual[0],records
        assert '"--backend=native"' in actual[0] and '"-std=c++26"' in actual[0],actual
        assert f'"--sysroot={cxc.parent.parent/"sysroot"}"' in actual[0] and '"-nostdinc"' in actual[0] and '"-nostdinc++"' in actual[0],actual
        link_rows=[row for row in records if '"--linker=cxclinker"' in row]
        assert len(link_rows)==int(linked),records
        if linked:
            assert '"--compile-device=cpu"' in link_rows[0] and '"--link-facts"' in link_rows[0],link_rows
            assert ".native-link-facts.json" in link_rows[0],link_rows
            assert f'"--sysroot={cxc.parent.parent/"sysroot"}"' in link_rows[0],link_rows
        return records
    pos=project("positive", """#include <cstdint>
namespace calc { int answer() { std::int32_t n=41; n=42; return n; } }
int main(){return calc::answer();}
""")
    # The same selected actual SDK must serve query and build. This is a
    # discovery action, not a second compile or a later SDK installation.
    query=call(pos,"toolchain","show","--json","--target","linux-x64",trace="sdk-query.exec")
    query_info=json.loads(query.stdout)
    discovered=query_info["nativeSdk"]
    assert discovered["schema"]=="cxc.native-sdk-discovery.v1" and discovered["scope"]=="native-sdk-layout-v1",discovered
    assert discovered["accepted"] is True and discovered["backend"]=="native" and discovered["profile"]=="native-minimal",discovered
    assert discovered["target"]=="linux-x64" and discovered["triple"]=="x86_64-pc-linux-gnu",discovered
    assert discovered["capabilities"]["moduleProviderScope"]=="native-module-provider-v1" and discovered["capabilities"]["moduleImporterScope"]=="native-module-importer-v1",discovered
    assert discovered["capabilities"]["moduleBatchScope"]=="native-module-batch-v1",discovered
    assert discovered["capabilities"]["tuDependencyScope"]=="native-tu-dependencies-v1",discovered
    assert discovered["assemblyScope"]=="native-sdk-components-v1" and discovered["selectedComponents"]==["core"],discovered
    assert discovered["capabilities"]["typedFactsScope"]=="native-typed-facts-v1" and discovered["capabilities"]["diagnosticFactsScope"]=="native-production-diagnostics-v1",discovered
    assert discovered["capabilities"]["strictRuleScope"]=="native-language-rules-v1",discovered
    assert discovered["capabilities"]["ownershipSummaryScope"]=="native-interprocedural-ownership-v1",discovered
    assert discovered["root"]==str(cxc.parent.parent) and discovered["driver"]==str(cxc) and discovered["driverIdentity"]=="same-file",discovered
    assert discovered["sysroot"]==str(cxc.parent.parent/"sysroot") and Path(discovered["sysroot"]).is_dir(),discovered
    assert query_info["scanner"] is None and query_info["std"] is None,query_info
    for name in ("driver","frontend","linker","runtime"):
        assert discovered["components"][name]["available"] is True and discovered["components"][name]["path"]==str(cxc),discovered
    header_root=Path(discovered["sysroot"])/"usr/include"
    runtime_archive=Path(discovered["sysroot"])/"usr/lib/libcxrt-minimal.a"
    assert discovered["components"]["headers"]=={"available":True,"kind":"directory","path":str(header_root)},discovered
    assert discovered["components"]["libraries"]=={"available":True,"kind":"archive","path":str(runtime_archive)},discovered
    assert header_root.is_dir() and runtime_archive.is_file(),discovered
    for name in ("manifestBytes","pathProbes","driverBytes","headerFiles","archiveBytes","archiveMembers"):
        assert type(discovered["work"][name]) is int and discovered["work"][name]>0,discovered
    assert discovered["work"]["headerFiles"]==10 and discovered["work"]["archiveMembers"]==2 and discovered["work"]["archiveBytes"]==runtime_archive.stat().st_size,discovered
    sdk_records=[row for row in (pos/"sdk-query.exec").read_text().splitlines() if "execve(" in row and re.search(r"= 0$",row)]
    assert len([row for row in sdk_records if f'execve("{cxc}"' in row and '"sdk", "inspect"' in row])==1,sdk_records
    assert not any('"-c"' in row or '"--linker=cxclinker"' in row or "-print-search-dirs" in row or "-print-prog-name" in row for row in sdk_records),sdk_records
    legacy=call(pos,"toolchain","--json",trace="legacy-query.exec",check=False)
    assert legacy.returncode!=0,legacy
    assert f'execve("{cxc}"' not in (pos/"legacy-query.exec").read_text()
    # Native scope allows only what its typed rules prove, with no GCC frontend.
    res=call(pos,"build","--offline","--json","-j1",trace="build.exec")
    doc=json.loads(res.stdout);report=doc.get("data",doc)
    assert report["compiler"]["nativeSdk"]==discovered,report["compiler"]
    assert report["nativeSafety"]=={"scope":"native-runtime-scope-v1","fullStrict":False,"frontend":"CXCfronted"},report
    assert report["compiled"]==1 and len(report["units"])==1,report
    evidence=report["units"][0]["nativeSafety"]
    assert evidence["policy"]["schema"]=="cxc.native.safety.v1",evidence
    assert evidence["policy"]["cxxEdition"]==26 and evidence["policy"]["rulesScope"]=="native-language-rules-v1",evidence
    assert evidence["summary"]["sourceFunctionsChecked"]==evidence["summary"]["functions"]+evidence["summary"]["constantOnlyFunctions"],evidence
    assert evidence["summary"]["validatedLowIR"] is True and evidence["summary"]["cfgNodes"]>=evidence["summary"]["functions"] and evidence["summary"]["cfgWorkSteps"]>=evidence["summary"]["cfgNodes"] and evidence["summary"]["cfgScheduleNodeSteps"]>0,evidence
    assert evidence["summary"]["accepted"] and evidence["summary"]["errors"]==0 and evidence["summary"]["unsafe"]==0,evidence
    assert evidence["summary"]["referenceBindings"]==0 and evidence["summary"]["closedAliasReads"]==0,evidence
    for name in ("typeIdentityChecks","lookupIdentityChecks","conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses","constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks","constantValueChecks","constantCallChecks","editionFeatureChecks","sourceFunctionsChecked","constantOnlyFunctions","loopProofChecks","controlTransferChecks","cfgNodes","cfgEdges","cfgWorkSteps","cfgEdgeWorkSteps","cfgRounds","cfgBlocks","cfgInstructions","cfgScheduleNodeSteps","cfgScheduleEdgeSteps","objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks","objectMemoryRegions","objectFieldReads","objectFieldWrites","machineFunctions","machineInstructions","machineCodeBytes","machineBranchChecks","machineRelocationChecks","machineSectionChecks","machineSymbolChecks","machineMirInstructions","machinePrunedFunctions","objectBytes","abiFunctions","abiCalls","abiParameterChecks","abiReturnChecks","abiRegisterArguments","abiStackArguments","abiStackArgumentBytes","abiSymbolChecks","abiMangledSymbols","abiCLinkageSymbols","runtimeFunctionChecks","runtimeCallChecks","noexceptFunctionChecks","noexceptExpressionChecks","integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells","sharedLoanChecks","exclusiveLoanChecks","lexicalLoanEnds","mutableAliasWrites"):
        assert type(evidence["summary"][name]) is int and evidence["summary"][name]>=0,evidence
    # The actual old scalar application has no candidate for the new
    # integer solver. The dedicated rule witness below must do real work.
    assert all(evidence["summary"][name]==0 for name in ("integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells")),evidence
    assert evidence["summary"]["selectedCallChecks"]>0,evidence
    for name in ("objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks","objectMemoryRegions","objectFieldReads","objectFieldWrites"):
        assert evidence["summary"][name]==0,evidence
    assert evidence["summary"]["templateInstanceChecks"]==0 and evidence["summary"]["templateCallChecks"]==0,evidence
    assert evidence["summary"]["templateInstanceReuses"]==0 and evidence["summary"]["constraintSelectionChecks"]==0 and evidence["summary"]["specializationChecks"]==0,evidence
    assert evidence["summary"]["normalizedConstraintSelectionChecks"]==0,evidence
    machine=evidence["summary"]
    assert machine["validatedMachine"] is True and machine["validatedObject"] is True,machine
    assert machine["validatedABI"] is True and machine["abiCalls"]>0,machine
    assert machine["runtimeFunctionChecks"]>0 and machine["runtimeCallChecks"]>0,machine
    assert machine["abiFunctions"]==machine["machineFunctions"]+machine["machinePrunedFunctions"],machine
    assert machine["abiSymbolChecks"]==machine["machineFunctions"],machine
    assert machine["abiParameterChecks"]==machine["abiRegisterArguments"]+machine["abiStackArguments"],machine
    assert machine["abiStackArgumentBytes"]==8*machine["abiStackArguments"],machine
    assert machine["abiMangledSymbols"]+machine["abiCLinkageSymbols"]<=machine["abiSymbolChecks"],machine
    assert machine["abiReturnChecks"]>=machine["abiFunctions"],machine
    assert 0<machine["machineFunctions"]<=machine["functions"],machine
    assert machine["machineInstructions"]>=machine["machineFunctions"] and machine["machineCodeBytes"]>=machine["machineInstructions"],machine
    assert machine["machineMirInstructions"]>0 and machine["machineSymbolChecks"]>=machine["machineFunctions"] and machine["machineSectionChecks"]>0,machine
    actual_object=Path(report["units"][0]["object"])
    depfile=Path(str(actual_object)+".d").read_text()
    for name in ("cstdint","stdint.h"):
        assert str(header_root/name).replace(" ","\\ ") in depfile,depfile
    assert actual_object.is_file() and actual_object.stat().st_size==machine["objectBytes"]>=machine["machineCodeBytes"],machine
    exe=Path(next(iter(report["outputs"].values())))
    assert exe.read_bytes()[:4]==b"\x7fELF" and subprocess.run([str(exe)],cwd=pos).returncode==42
    link=next(iter(report["linkDetails"].values()))["nativeLink"]
    proof=link["proof"]
    assert link["schema"]=="cxc.native-link-facts.v1" and link["requested"]=="cpu",link
    assert proof["scope"]=="native-link-scope-v1" and proof["linker"]=="cxclinker" and proof["target"]=="linux-x86_64",proof
    assert all(proof[k] is True for k in ("accepted","validatedInputs","validatedImage")),proof
    for name in ("objects","archiveInputs","archiveMembersDecoded","archiveMembersSelected","inputSectionsChecked","inputSymbolsChecked","inputRelocationsChecked","sections","symbols","relocations","entryAddress","textBytes","rodataBytes","dataBytes","bssBytes","executableBytes"):
        assert type(proof[name]) is int and proof[name]>=0,proof
    assert all(proof[name]>0 for name in ("objects","sections","symbols","entryAddress","textBytes","executableBytes")),proof
    assert proof["archiveMembersSelected"]<=proof["archiveMembersDecoded"] and proof["executableBytes"]==exe.stat().st_size,proof
    assert proof["sdkScope"]=="native-sdk-installed-v1" and proof["sdkRoot"]==discovered["root"] and proof["sdkSysroot"]==discovered["sysroot"] and proof["sdkRuntimeArchive"]==str(runtime_archive),proof
    assert type(proof["sdkRuntimeMembersDecoded"]) is int and proof["sdkRuntimeMembersDecoded"]==discovered["work"]["archiveMembers"],proof
    assert type(proof["sdkRuntimeMembersSelected"]) is int and 0<=proof["sdkRuntimeMembersSelected"]<=proof["sdkRuntimeMembersDecoded"],proof
    assert proof["runtimeScope"]=="native-runtime-scope-v1",proof
    for name in ("runtimeMemberRequests","runtimeMemberHits","runtimeMembersBuilt","runtimeCoreObjects","runtimeSupportObjects","runtimeEhMembers","runtimeRttiMembers","runtimeTlsFileBytes","runtimeTlsMemoryBytes","runtimeTlsBlockBytes","runtimeTlsRelocations"):
        assert type(proof[name]) is int and proof[name]>=0,proof
    assert proof["runtimeMemberRequests"]==proof["runtimeMemberHits"]+proof["runtimeMembersBuilt"],proof
    assert proof["runtimeCoreObjects"]+proof["runtimeSupportObjects"]<=proof["objects"],proof
    assert proof["runtimeTlsStartup"] is False and all(proof[name]==0 for name in ("runtimeTlsFileBytes","runtimeTlsMemoryBytes","runtimeTlsBlockBytes","runtimeTlsRelocations")),proof
    assert all(link[name]["gpu"]==0 for name in ("symbols","archives","relocations")),link
    assert link["relocations"]["pc64Gpu"]==0 and link["relocations"]["fallbackSections"]==0,link
    build_records=verify_trace(pos,"build.exec",True)
    assert not any("--typed-facts=" in row or "--diagnostic-facts=" in row for row in build_records),build_records
    assert "typedFacts" not in report["units"][0] and "diagnosticFacts" not in report["units"][0],report["units"][0]
    run=call(pos,"run","--offline",trace="run.exec",check=False)
    assert run.returncode==42,run
    run_records=verify_trace(pos,"run.exec",True)
    # Change the exact previous application to a separately provable TU
    # without an entry point. The actual linker must reject; never execute
    # a previous verified executable or promote a pending output.
    old_size=exe.stat().st_size
    (pos/"main.cpp").write_text("int helper(){return 0;}\n")
    failure=call(pos,"run","--offline",trace="missing-main.exec",check=False)
    assert failure.returncode==1 and "error[CX4010]" in failure.stderr+failure.stdout and "No linked definition for main" in failure.stderr+failure.stdout,failure
    link_failure_records=verify_trace(pos,"missing-main.exec",True)
    assert not any(f'execve("{exe}"' in row for row in link_failure_records),link_failure_records
    assert exe.is_file() and exe.stat().st_size==old_size
    assert not any(pos.rglob("*.pending")) and not any(pos.rglob("*.native-link-facts.json"))
    (pos/"main.cpp").write_text("#include <cstdint>\nnamespace calc { int answer() { std::int32_t n=41; n=42; return n; } }\nint main(){return calc::answer();}\n")
    # Actual independent opt-in reports from the same real Strict compile.
    fact_build=call(pos,"build","--offline","--json","--typed-facts","--diagnostic-facts","-j1",trace="typed-build.exec")
    fact_doc=json.loads(fact_build.stdout);fact_report=fact_doc.get("data",fact_doc)
    fact_unit=fact_report["units"][0]
    typed=fact_unit["typedFacts"];diag=fact_unit["diagnosticFacts"]
    assert typed["schema"]=="cxc.native-typed-facts.v1" and typed["scope"]=="native-typed-facts-v1" and typed["safety"]=="strict",typed
    assert typed["accepted"] is True and typed["columnUnit"]=="byte" and typed["cxxEdition"]==26,typed
    assert typed["work"]["typeRows"]==len(typed["types"]) and typed["work"]["entityRows"]==len(typed["entities"]) and typed["work"]["directCalls"]>0,typed["work"]
    assert typed["work"]["declarations"]==len(typed["declarations"]) and typed["work"]["expressions"]==len(typed["expressions"]),typed["work"]
    assert typed["imports"]==[] and str(header_root/"cstdint") in typed["dependencies"] and str(header_root/"stdint.h") in typed["dependencies"],typed
    assert diag["schema"]=="cxc.native-diagnostic-facts.v1" and diag["accepted"] is True and diag["complete"] is True,diag
    fact_records=verify_trace(pos,"typed-build.exec",True)
    actual_fact_row=next(row for row in fact_records if f'execve("{cxc}"' in row and '"-c"' in row)
    assert actual_fact_row.count("--typed-facts=")==1 and actual_fact_row.count("--diagnostic-facts=")==1,actual_fact_row
    assert not (pos/".cx/compile_facts.json").exists() and "compileFactsFile" not in fact_report
    current_obj=Path(fact_unit["object"])
    (pos/"main.cpp").write_text("int main(){return unresolved_name;}\n")
    fact_failure=call(pos,"build","--offline","--json","--typed-facts","--diagnostic-facts","-j1",trace="typed-failed.exec",check=False)
    assert fact_failure.returncode!=0,fact_failure
    failed_doc=json.loads(fact_failure.stdout);failed_diag=failed_doc["diagnosticFacts"]
    assert failed_diag["accepted"] is False and failed_diag["diagnosticCount"]>0 and "typedFacts" not in failed_doc,failed_doc
    actual_error=next(row for row in failed_diag["diagnostics"] if "undeclared name" in row["message"])
    assert actual_error["severity"]=="error" and actual_error["stage"]=="semantic",actual_error
    assert actual_error["location"]["line"]==1 and actual_error["location"]["column"]==19,actual_error
    assert actual_error["location"]["columnUnit"]=="byte",actual_error
    failed_fact_records=verify_trace(pos,"typed-failed.exec",False)
    assert not current_obj.exists() and not (pos/".cx/compile_facts.json").exists()
    (pos/"main.cpp").write_text("#include <cstdint>\nnamespace calc { int answer() { std::int32_t n=41; n=42; return n; } }\nint main(){return calc::answer();}\n")
    # One genuine provider-only CXC action, not GCC/BMI reconstruction or a link.
    provider=project("provider", "")
    (provider/"main.cpp").unlink()
    (provider/"provider.cppm").write_text("""export module default_provider;
static int local_answer() noexcept { return 42; }
export extern "C" int public_answer() noexcept { return local_answer(); }
""")
    (provider/"cx.toml").write_text("""[package]
name = "default-provider"
version = "0.1.0"
cpp = 26
exports = ["default_provider"]
[toolchain]
compiler = "cxc"
[native]
kind = "static"
output = "libdefault-provider.a"
modules = true
sources = ["provider.cppm"]
[native.module-interfaces]
"provider.cppm" = "PUBLIC"
""")
    actual_provider=call(provider,"build","--offline","--json","-j1",trace="provider.exec")
    provider_doc=json.loads(actual_provider.stdout);provider_report=provider_doc.get("data",provider_doc)
    assert provider_report["providerOnly"] is True and provider_report["compiled"]==1,provider_report
    assert provider_report["links"]=={} and provider_report["linkDetails"]=={},provider_report
    provider_proof=provider_report["nativeModuleProvider"]
    assert provider_proof["schema"]=="cxc.native-module-provider.v1" and provider_proof["scope"]=="native-module-provider-v1",provider_proof
    assert provider_proof["module"]=="default_provider" and provider_proof["cxxEdition"]==26 and provider_proof["target"]=="linux-x64",provider_proof
    assert all(provider_proof[k] is True for k in ("validatedBmi","validatedObject","accepted")),provider_proof
    assert provider_proof["exportedFunctions"]==1 and provider_proof["privateFunctions"]==1 and provider_proof["typedDeclarations"]==2,provider_proof
    assert provider_proof["source"]==str(provider/"provider.cppm"),provider_proof
    export=provider_proof["exportRecords"][0]
    assert export["name"]=="public_answer" and export["symbol"]=="public_answer" and export["linkage"]=="C" and export["attachment"]=="global-module" and export["noexcept"] is True,export
    provider_object=Path(provider_report["outputs"]["object"]);provider_bmi=Path(provider_report["outputs"]["bmi"])
    assert provider_proof["object"]==str(provider_object) and provider_proof["bmi"]==str(provider_bmi),provider_proof
    assert provider_object.read_bytes()[:4]==b"\x7fELF" and provider_bmi.read_bytes()[:8]==b"CXCBMI17"
    assert provider_object.stat().st_size==provider_proof["objectBytes"] and provider_bmi.stat().st_size==provider_proof["bmiBytes"],provider_proof
    provider_safety=provider_report["units"][0]["nativeSafety"]
    assert provider_safety["summary"]["accepted"] is True and provider_safety["summary"]["objectBytes"]==provider_proof["objectBytes"],provider_safety
    provider_records=verify_trace(provider,"provider.exec",False)
    assert any('"--module-provider=default_provider"' in row and "--module-bmi=" in row and "--module-facts=" in row for row in provider_records),provider_records
    assert not any(provider.rglob("*.a")) and not any(provider.rglob("*.gcm"))
    before_dirs=set(provider_object.parent.parent.iterdir())
    refused=call(provider,"run","--offline",trace="provider-run.exec",check=False)
    assert refused.returncode!=0 and "provider-only build" in refused.stderr+refused.stdout,refused
    assert set(provider_object.parent.parent.iterdir())==before_dirs and provider_object.is_file() and provider_bmi.is_file()
    provider_run_trace=(provider/"provider-run.exec").read_text()
    assert '"-c"' not in provider_run_trace and "--linker=cxclinker" not in provider_run_trace and f'execve("{provider_object}"' not in provider_run_trace,provider_run_trace
    # Explicit ordinary module importer: one workspace edge, independent
    # physical provider/BMI and importer object, then real internal link.
    module_app=root/"module-project";module_app.mkdir()
    (module_app/"provider").mkdir();(module_app/"app").mkdir()
    (module_app/"cx.toml").write_text("""[workspace]
default = "app"
[workspace.members]
provider = "provider"
app = "app"
""")
    (module_app/"provider/cx.toml").write_text("""[package]
name = "provider"
version = "0.1.0"
cpp = 26
exports = ["default_imported"]
[toolchain]
compiler = "cxc"
[native]
kind = "static"
modules = true
output = "libprovider.a"
sources = ["provider/provider.cppm"]
[native.module-interfaces]
"provider/provider.cppm" = "PUBLIC"
""")
    (module_app/"provider/provider.cppm").write_text("""export module default_imported;
static int local_answer() noexcept { return 42; }
export extern "C" int imported_answer() noexcept { return local_answer(); }
""")
    (module_app/"app/cx.toml").write_text("""[package]
name = "app"
version = "0.1.0"
cpp = 26
[dependencies]
provider = "workspace"
[toolchain]
compiler = "cxc"
[native]
kind = "app"
modules = true
output = "consumer"
sources = ["app/main.cpp"]
""")
    (module_app/"app/main.cpp").write_text("import default_imported;\nint main(){return imported_answer();}\n")
    def module_trace(name,ordinary,linked):
        records=[row for row in (module_app/name).read_text().splitlines() if "execve(" in row and re.search(r"= 0$",row)]
        assert not any(re.search(r'(?:cc1plus|clang(?:\+\+)?|g\+\+)["/]',row) or "-print-search-dirs" in row or ".gcm" in row for row in records),records
        compile_rows=[row for row in records if f'execve("{cxc}"' in row and '"-c"' in row]
        assert len(compile_rows)==2 and "--module-provider=default_imported" in compile_rows[0] and '"--strict"' in compile_rows[0],records
        assert "--module-import=default_imported=" in compile_rows[1] and "--module-import-facts=" in compile_rows[1],records
        assert ('"--strict"' not in compile_rows[1]) is ordinary,records
        assert ('"--safety-report=' not in compile_rows[1]) is ordinary,records
        assert any('"--linker=cxclinker"' in row for row in records) is linked,records
        return records
    module_built=call(module_app,"build","--mode","ordinary-module","--offline","--json","--typed-facts","--diagnostic-facts","-j1",trace="module-build.exec")
    module_doc=json.loads(module_built.stdout);module_report=module_doc.get("data",module_doc)
    assert module_report["providerOnly"] is False and module_report["status"]=="linked" and module_report["moduleImportMode"]=="ordinary-native" and module_report["compiled"]==2,module_report
    module_proof=module_report["nativeModuleImport"];module_provider=module_report["nativeModuleProvider"]
    assert module_proof["schema"]=="cxc.native-module-importer.v1" and module_proof["scope"]=="native-module-importer-v1" and module_proof["safety"]=="ordinary-native" and module_proof["bodySafety"]=="unproved",module_proof
    assert all(module_proof[k] is True for k in ("accepted","validatedBmis","validatedObject")),module_proof
    assert module_proof["modulesLoaded"]==1 and module_proof["importedFunctions"]==1 and module_proof["typedBindings"]==1 and module_proof["importedCalls"]>0,module_proof
    assert module_proof["bmiBytes"]==module_provider["bmiBytes"] and module_proof["importedSymbols"]==["imported_answer"],module_proof
    assert module_proof["modules"][0]["bmi"]==module_provider["bmi"],module_proof
    module_outputs=module_report["outputs"]
    module_exe=Path(module_outputs["app"]);module_obj=Path(module_outputs["importerObject"])
    assert module_report["units"][0]["nativeSafety"]["summary"]["accepted"] is True and "nativeSafety" not in module_report["units"][1] and "nativeSafety" not in module_report,module_report
    assert module_obj.stat().st_size==module_proof["objectBytes"] and module_exe.read_bytes()[:4]==b"\x7fELF",module_proof
    assert next(iter(module_report["linkDetails"].values()))["nativeLink"]["proof"]["validatedImage"] is True,module_report
    importer_typed=module_report["units"][1]["typedFacts"];importer_diag=module_report["units"][1]["diagnosticFacts"]
    assert "typedFacts" not in module_report["units"][0] and "diagnosticFacts" not in module_report["units"][0],module_report
    assert importer_typed["safety"]=="ordinary-native" and importer_typed["imports"]==[{"name":"default_imported","bmi":module_provider["bmi"]}],importer_typed
    assert any(row["name"]=="imported_answer" and row["imported"] is True and row["module"]=="default_imported" for row in importer_typed["entities"]),importer_typed
    assert importer_diag["accepted"] is True and importer_typed["work"]["directCalls"]>0,importer_typed
    module_records=module_trace("module-build.exec",True,True)
    module_compile_rows=[row for row in module_records if f'execve("{cxc}"' in row and '"-c"' in row]
    assert "--typed-facts=" not in module_compile_rows[0] and "--diagnostic-facts=" not in module_compile_rows[0],module_compile_rows
    assert module_compile_rows[1].count("--typed-facts=")==1 and module_compile_rows[1].count("--diagnostic-facts=")==1,module_compile_rows
    imported_run=call(module_app,"run","--mode","ordinary-module","--offline","--json",trace="module-run.exec",check=False)
    assert imported_run.returncode==42,imported_run
    run_doc=json.loads(imported_run.stdout)
    assert run_doc["nativeModuleImport"]["bodySafety"]=="unproved" and run_doc["moduleImportMode"]=="ordinary-native",run_doc
    module_run_records=module_trace("module-run.exec",True,True)
    mixed_mode=call(module_app,"run","--mode","ordinary-module","--max-steps","1","--offline",trace="module-mixed-mode.exec",check=False)
    assert mixed_mode.returncode!=0 and "interpreter options require interpret mode" in mixed_mode.stderr+mixed_mode.stdout,mixed_mode
    assert f'execve("{cxc}"' not in (module_app/"module-mixed-mode.exec").read_text()
    before_attempts=set(module_obj.parent.parent.iterdir())
    rejected_import=call(module_app,"run","--offline",trace="module-strict.exec",check=False)
    assert rejected_import.returncode!=0 and "native module importer cannot prove imported body safety in Strict mode" in rejected_import.stderr+rejected_import.stdout,rejected_import
    strict_records=module_trace("module-strict.exec",False,False)
    assert set(module_obj.parent.parent.iterdir())==before_attempts and module_exe.is_file(),strict_records
    assert not any(f'execve("{module_exe}"' in row or '/consumer"' in row and "execve(" in row for row in strict_records),strict_records
    grouped=project("strict-program","extern \"C\" int read_answer(const int& value) noexcept;\nint main(){const int value=42; return read_answer(value); }\n")
    (grouped/"provider.cpp").write_text('extern "C" int read_answer(const int& value) noexcept { return value; }\n')
    (grouped/"cx.toml").write_text(manifest.replace('sources = ["main.cpp"]','sources = ["provider.cpp", "main.cpp"]'))
    def grouped_trace(filename,linked):
        records=verify_trace(grouped,filename,linked)
        actual=next(row for row in records if f'execve("{cxc}"' in row and '"-c"' in row)
        assert actual.count("--ownership-facts=")==1 and '"--strict-program"' in actual,actual
        assert actual.index(str(grouped/"provider.cpp"))<actual.index(str(grouped/"main.cpp")),actual
        assert not any("--typed-facts=" in row or "--diagnostic-facts=" in row for row in records),records
        return records
    grouped_build=call(grouped,"build","--mode","strict-program","--offline","--json","-j1",trace="group-build.exec")
    grouped_doc=json.loads(grouped_build.stdout);grouped_report=grouped_doc.get("data",grouped_doc)
    ownership=grouped_report["nativeOwnership"];unit=grouped_report["units"][0]
    group_obj=Path(unit["object"]);group_app=Path(grouped_report["outputs"]["app"])
    assert grouped_report["compiled"]==1 and grouped_report["cached"]==0 and len(grouped_report["units"])==1,grouped_report
    assert ownership["schema"]=="cxc.native-ownership-facts.v1" and ownership["scope"]=="native-interprocedural-ownership-v1",ownership
    assert ownership["accepted"] is True and ownership["bodySafety"]=="proved-closed-source",ownership
    assert ownership["sources"]==unit["sources"]==[str(grouped/"provider.cpp"),str(grouped/"main.cpp")],ownership
    assert ownership["object"]==str(group_obj) and ownership["objectBytes"]==group_obj.stat().st_size==unit["nativeSafety"]["summary"]["objectBytes"],ownership
    assert unit["nativeSafety"]["summary"]["accepted"] is True and ownership["work"]["translationUnits"]==2,unit
    assert unit["nativeSafety"]["policy"]["rulesScope"]=="native-language-rules-v1",unit
    assert unit["nativeSafety"]["summary"]["integerRuleChecks"]==unit["nativeSafety"]["summary"]["integerRuleProved"],unit
    aw=ownership["work"]
    assert aw["summaryBuilds"]==aw["functions"] and aw["summaryReuses"]==aw["edges"] and aw["crossUnitEdges"]>0,aw
    assert aw["borrowParameterChecks"]>0 and aw["borrowArgumentChecks"]>0 and aw["borrowReadChecks"]>0,aw
    assert group_app.is_file() and group_app.read_bytes()[:4]==b"\x7fELF"
    assert next(iter(grouped_report["linkDetails"].values()))["nativeLink"]["proof"]["executableBytes"]==group_app.stat().st_size
    group_records=grouped_trace("group-build.exec",True)
    grouped_run=call(grouped,"run","--mode","strict-program","--offline","--json","-j1",trace="group-run.exec",check=False)
    group_run_doc=json.loads(grouped_run.stdout)
    assert grouped_run.returncode==42 and group_run_doc["nativeOwnership"]["accepted"] is True,grouped_run
    run_app=Path(group_run_doc["outputs"]["app"])
    assert run_app!=group_app and run_app.is_file(),group_run_doc
    group_run_records=grouped_trace("group-run.exec",True)
    assert any(f'execve("{run_app}"' in row for row in group_run_records),group_run_records
    attempts=set(group_obj.parent.parent.iterdir())
    (grouped/"provider.cpp").write_text('extern "C" int read_answer(const int& value) noexcept { int uninitialized; return uninitialized; }\n')
    invalid=call(grouped,"run","--mode","strict-program","--offline","--json","-j1",trace="group-invalid.exec",check=False)
    assert invalid.returncode!=0 and "CXN1003" in invalid.stdout+invalid.stderr,invalid
    group_bad_records=grouped_trace("group-invalid.exec",False)
    assert set(group_obj.parent.parent.iterdir())==attempts
    assert not any(f'execve("{app}"' in row for row in group_bad_records for app in (group_app,run_app)),group_bad_records
    assert "nativeOwnership" not in json.loads(invalid.stdout)
    group_timing={"buildUs":grouped_report["timings"]["buildUs"],"unitActionUs":unit["microseconds"],
                  "nativeLinkActionUs":next(iter(grouped_report["linkDetails"].values()))["microseconds"]}
    def reject_evidence(result,code,line,column,unsupported):
        assert result.returncode!=0,(result.stdout,result.stderr)
        failure=json.loads(result.stdout)
        evidence=failure["safety"]["nativeSafety"]
        assert evidence["policy"]["scope"]=="native-runtime-scope-v1" and evidence["policy"]["rulesScope"]=="native-language-rules-v1" and evidence["policy"]["cxxEdition"]==26,evidence
        assert not evidence["summary"]["accepted"] and evidence["summary"]["errors"]==len(evidence["diagnostics"]),evidence
        assert type(evidence["summary"]["validatedLowIR"]) is bool and type(evidence["summary"]["validatedMachine"]) is bool and type(evidence["summary"]["validatedObject"]) is bool and type(evidence["summary"]["validatedABI"]) is bool,evidence
        for name in ("typeIdentityChecks","lookupIdentityChecks","conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses","constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks","constantValueChecks","constantCallChecks","editionFeatureChecks","sourceFunctionsChecked","constantOnlyFunctions","loopProofChecks","controlTransferChecks","cfgNodes","cfgEdges","cfgWorkSteps","cfgEdgeWorkSteps","cfgRounds","cfgBlocks","cfgInstructions","cfgScheduleNodeSteps","cfgScheduleEdgeSteps","objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks","objectMemoryRegions","objectFieldReads","objectFieldWrites","machineFunctions","machineInstructions","machineCodeBytes","machineBranchChecks","machineRelocationChecks","machineSectionChecks","machineSymbolChecks","machineMirInstructions","machinePrunedFunctions","objectBytes","abiFunctions","abiCalls","abiParameterChecks","abiReturnChecks","abiRegisterArguments","abiStackArguments","abiStackArgumentBytes","abiSymbolChecks","abiMangledSymbols","abiCLinkageSymbols","runtimeFunctionChecks","runtimeCallChecks","noexceptFunctionChecks","noexceptExpressionChecks","integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells","sharedLoanChecks","exclusiveLoanChecks","lexicalLoanEnds","mutableAliasWrites"):
            assert type(evidence["summary"][name]) is int and evidence["summary"][name]>=0,evidence
        expected=[row for row in evidence["diagnostics"] if row["code"]==code and
                  Path(row["file"]).name=="main.cpp" and row["line"]==line and row["column"]==column and
                  row["unsupported"] is unsupported]
        assert expected,evidence
        assert any(row["code"]==code and Path(row["source"]).name=="main.cpp" and
                   row["line"]==line and row["column"]==column and row["unsupported"] is unsupported
                   for row in failure["diagnostics"]),failure
        return evidence
    # Exercise the newly proved physical arithmetic and lexical exclusive loan
    # together on the default product, not on an ordinary compiler path.
    rules=project("strict-language-rules", """int main() {
    int value=1;
    { int& loan=value; loan=84; }
    return value/2;
}
""")
    rule_result=call(rules,"build","--offline","--json","-j1",trace="rules-build.exec")
    rule_doc=json.loads(rule_result.stdout);rule_report=rule_doc.get("data",rule_doc)
    rule_unit=rule_report["units"][0];rule_evidence=rule_unit["nativeSafety"];rule_summary=rule_evidence["summary"]
    assert rule_evidence["policy"]["rulesScope"]=="native-language-rules-v1",rule_evidence
    assert rule_summary["accepted"] and rule_summary["integerRuleChecks"]==rule_summary["integerRuleProved"]>0,rule_summary
    assert rule_summary["integerRuleWorkSteps"]>0 and rule_summary["exclusiveLoanChecks"]>0 and rule_summary["mutableAliasWrites"]>0 and rule_summary["lexicalLoanEnds"]>0,rule_summary
    rule_object=Path(rule_unit["object"]);rule_exe=Path(next(iter(rule_report["outputs"].values())))
    assert rule_object.stat().st_size==rule_summary["objectBytes"] and subprocess.run([str(rule_exe)],cwd=rules).returncode==42
    rule_records=verify_trace(rules,"rules-build.exec",True)
    # Change the exact previous project. The actual conflict must fail without
    # a linker action or execution of the previous successful application.
    (rules/"main.cpp").write_text("""int main() {
    int value=41;
    const int& loan=value;
    value=42;
    return loan;
}
""")
    invalid_rule=call(rules,"run","--offline","--json","-j1",trace="rules-reject.exec",check=False)
    assert invalid_rule.returncode!=0,invalid_rule
    invalid_doc=json.loads(invalid_rule.stdout);invalid_evidence=invalid_doc["safety"]["nativeSafety"]
    assert invalid_evidence["policy"]["rulesScope"]=="native-language-rules-v1" and invalid_evidence["summary"]["accepted"] is False,invalid_evidence
    finding=next(d for d in invalid_evidence["diagnostics"] if d["code"]=="CX2008" and Path(d["file"]).name=="main.cpp" and d["line"]==4 and d["column"]>0 and d["unsupported"] is False)
    assert any(d["code"]==finding["code"] and Path(d["source"]).name=="main.cpp" and d["line"]==finding["line"] and d["column"]==finding["column"] and d["unsupported"] is False for d in invalid_doc["diagnostics"]),invalid_doc
    rule_bad_records=verify_trace(rules,"rules-reject.exec",False)
    assert not any(f'execve("{rule_exe}"' in row for row in rule_bad_records) and not rule_object.exists(),rule_bad_records
    rules_timing={"buildUs":rule_report["timings"]["buildUs"],"unitActionUs":rule_unit["microseconds"],"nativeLinkActionUs":next(iter(rule_report["linkDetails"].values()))["microseconds"]}
    # Real source diagnostics reject, with no linking or execution.
    bad=project("uninitialized","int main(){int value; return value;}\n")
    res=call(bad,"build","--offline","--json","-j1",trace="bad.exec",check=False)
    uninitialized=reject_evidence(res,"CXN1003",1,30,False)
    bad_records=verify_trace(bad,"bad.exec",False)
    assert not any(bad.rglob("*.o")),list(bad.rglob("*.o"))
    external=project("unknown-call","// SPDX-License-Identifier: Apache-2.0\nint external();\nint unknown_call() {\n    return external();\n}\nint main(){return 0;}\n")
    res=call(external,"build","--offline","--json","-j1",trace="unknown.exec",check=False)
    unknown=reject_evidence(res,"CXN0001",4,12,True)
    unknown_records=verify_trace(external,"unknown.exec",False)
    assert not any(external.rglob("*.o")),list(external.rglob("*.o"))
    escape=project("escape","// SPDX-License-Identifier: Apache-2.0\nconst int& invalid() {\n    int local=7;\n    return local;\n}\nint main(){return 0;}\n")
    res=call(escape,"build","--offline","--json","-j1",trace="escape.exec",check=False)
    escaped=reject_evidence(res,"CX2004",4,12,False)
    escape_records=verify_trace(escape,"escape.exec",False)
    assert not any(escape.rglob("*.o")),list(escape.rglob("*.o"))
    # An actual failed semantic lookup happens before the typed report.
    # Preserve the compiler's diagnostic, but never fabricate type facts.
    unresolved=project("unresolved","int main(){return unresolved_name;}\n")
    res=call(unresolved,"build","--offline","--json","-j1",trace="lookup.exec",check=False)
    assert res.returncode!=0 and "main.cpp:1:19: undeclared name" in res.stderr+res.stdout,res
    unresolved_doc=json.loads(res.stdout)
    assert "nativeSafety" not in unresolved_doc.get("safety",{}),unresolved_doc
    assert "main.cpp:1:19" in res.stderr+res.stdout,res
    unresolved_records=verify_trace(unresolved,"lookup.exec",False)
    assert not any(unresolved.rglob("*.o")),list(unresolved.rglob("*.o"))
    for flags in [("--native",),("--native-strict",),("--strict",),("--compiler","gcc"),("--mode","ordinary-module"),("--mode","strict-program")]:
        res=call(pos,"build",*flags,"--offline",trace="conflict.exec",check=False)
        assert res.returncode!=0,res
    if a.hosted_cxc:
        command=[a.strace,"-f","-e","trace=execve","-s","8192","-o",str(pos/"hosted.exec"),
                 str(cx),"build","--offline"]
        res=subprocess.run(command,cwd=pos,env={**env,"CX_CXC":str(a.hosted_cxc.resolve())},
                           text=True,capture_output=True,timeout=180)
        assert res.returncode!=0 and "independent CXCfronted SDK" in res.stderr+res.stdout,res
        trace=(pos/"hosted.exec").read_text()
        assert "-print-prog-name" not in trace and "-dumpfullversion" not in trace and "-print-search-dirs" not in trace,trace
    if a.previous_native_cxc:
        prior=a.previous_native_cxc.resolve()
        info=json.loads(subprocess.check_output([str(prior),"--backend=native","--version","--json"],text=True))
        assert info["safetyScope"]=="native-runtime-scope-v1" and info.get("linkProofScope")=="native-link-scope-v1" and info.get("sdkDiscoverySchema")=="cxc.native-sdk-discovery.v1" and info.get("moduleProviderScope")=="native-module-provider-v1" and info.get("moduleImporterScope")=="native-module-importer-v1" and info.get("typedFactsScope")=="native-typed-facts-v1" and info.get("ownershipSummaryScope")=="native-interprocedural-ownership-v1" and info.get("strictRuleScope")=="native-language-rules-v1" and info.get("moduleBatchScope")=="native-module-batch-v1" and info.get("tuDependencyScope")=="native-tu-dependencies-v1" and info.get("sdkAssemblyScope")!="native-sdk-components-v1",info
        command=[a.strace,"-f","-e","trace=execve","-s","8192","-o",str(pos/"previous.exec"),
                 str(cx),"build","--offline"]
        res=subprocess.run(command,cwd=pos,env={**env,"CX_CXC":str(prior)},
                           text=True,capture_output=True,timeout=180)
        assert res.returncode!=0 and "native-sdk-components-v1" in res.stderr+res.stdout,res
        trace=(pos/"previous.exec").read_text()
        assert '"-c"' not in trace and "--linker=cxclinker" not in trace,trace
    # Retain the observed CX receipt durations; these are action durations,
    # not a benchmark or a fabricated front/backend split.
    timing={"buildUs":report["timings"]["buildUs"],
            "unitActionUs":[unit["microseconds"] for unit in report["units"]],
            "nativeLinkActionUs":[detail["microseconds"] for detail in report["linkDetails"].values()]}
    assert type(timing["buildUs"]) is int and timing["buildUs"]>=0,timing
    assert len(timing["unitActionUs"])==1 and len(timing["nativeLinkActionUs"])==1,timing
    assert all(type(v) is int and v>=0 for v in timing["unitActionUs"]+timing["nativeLinkActionUs"]),timing
    print(json.dumps({"profile":report["nativeSafety"],"summary":evidence["summary"],
                     "observedActionTiming":timing,"nativeSdk":discovered,"nativeLink":link,"nativeModuleProvider":provider_proof,"nativeModuleImport":module_proof,"moduleImportMode":"ordinary-native","nativeOwnership":ownership,"groupTiming":group_timing,"languageRules":rule_evidence,"languageRuleRejected":invalid_evidence,"languageRulesTiming":rules_timing,"changedGroupRejectedWithoutOldExec":True,"typedFacts":typed,"diagnosticFacts":diag,"rejectedDiagnosticFacts":failed_diag,"importerTypedFacts":importer_typed,"providerOnly":True,"providerTiming":provider_report["timings"],"missingEntryRejectedWithoutOldExec":True,
                     "programExit":42,"uninitializedRejected":True,"unknownExternalCallRejected":True,
                     "noFullStrictDowngrade":True,"nativeSafeDefault":True,"escapeRejected":True,"unresolvedLookupNoInventedEvidence":True,"actualRejectedEvidence":[uninitialized,unknown,escaped],"execReceipts":rule_records+rule_bad_records+group_records+group_run_records+group_bad_records+fact_records+failed_fact_records+module_records+module_run_records+strict_records+provider_records+sdk_records+build_records+run_records+link_failure_records+bad_records+unknown_records+escape_records+unresolved_records}))
