// SPDX-License-Identifier: Apache-2.0
#include "../src/native_cxc_profile.hpp"
#include <cassert>
#include <fstream>
int main(int argc, char** argv) {
    using namespace cx;
    auto admit=[](std::string_view data){return native_runtime_strict_report(data,26);};
    auto inspect=[](std::string_view data){return native_runtime_strict_evidence(data,26);};
    for(int edition:{11,14,17,20,23,26,29}) {
        assert(native_edition_argument(Strings{"-std=c++"+std::to_string(edition),"-c","main.cpp"})==edition);
        assert(native_edition_argument(Strings{"-std=gnu++"+std::to_string(edition)})==edition);
    }
    assert(!native_edition_argument(Strings{}));
    assert(!native_edition_argument(Strings{"-std=c++99"}));
    assert(!native_edition_argument(Strings{"-std=c++2b"}));
    assert(!native_edition_argument(Strings{"-std=c++26","-std=c++29"}));
    assert(!native_edition_argument(Strings{"-std=c++26","--std=c++23"}));
    assert(!native_edition_argument(Strings{"-std=c++26","-std","c++20"}));
    auto identity=Json::parse(R"({"schema":"cxc.driver.v1","available":true,"version":"0.1.0","backend":"native","backendSelection":{"selected":"native"},"inProcess":true,"gnuDriver":null,"targetSelection":{"selected":"linux","status":"known","pointerBytes":8,"longBytes":8}})");
    auto valid=native_cxc_identity(identity,"linux-x64");
    assert(valid && valid->version=="0.1.0" && std::string_view(NativeCxcIdentity::target_triple())=="x86_64-linux");
    assert(!native_cxc_identity(identity,"linux-arm64"));
    auto invalid=[&](auto path,auto value){auto copy=identity;copy[Json::json_pointer(path)]=value;assert(!native_cxc_identity(copy,"linux-x64"));};
    invalid("/backend","gcc"); invalid("/backendSelection/selected","gcc");
    invalid("/gnuDriver","/usr/bin/g++"); invalid("/inProcess",false);
    invalid("/available",false); invalid("/version",17);
    invalid("/targetSelection/pointerBytes",4); invalid("/targetSelection/status","unknown");
    invalid("/targetSelection/selected","windows");
    identity.erase("gnuDriver"); assert(!native_cxc_identity(identity,"linux-x64"));

    auto profile=Json{{"backend","native"},{"frontend","CXCfronted"},{"safetyFrontend","cxc.native.safety.v1"},{"safetyScope","native-runtime-scope-v1"},{"strictRuleScope","native-language-rules-v1"},{"fullStrict",false}};
    assert(native_runtime_strict_capability(profile));
    auto prior=profile;prior["safetyScope"]="native-scalar-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-borrow-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-types-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-conversion-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-template-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-constraint-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-constant-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-language-edition-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-cfg-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-object-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-machine-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    prior["safetyScope"]="native-abi-scope-v1";
    assert(!native_runtime_strict_capability(prior));
    auto missing_rules=profile;missing_rules.erase("strictRuleScope");assert(!native_runtime_strict_capability(missing_rules));
    missing_rules=profile;missing_rules["strictRuleScope"]="unknown";assert(!native_runtime_strict_capability(missing_rules));
    profile["fullStrict"]=true;assert(!native_runtime_strict_capability(profile));
    auto policy=Json::parse(R"({"kind":"policy","schema":"cxc.native.safety.v1","mode":1,"backend":"native","frontend":"CXCfronted","scope":"native-runtime-scope-v1","rulesScope":"native-language-rules-v1","coreUnionScope":"native-core-active-union-v1","coreArrayScope":"native-core-fixed-array-v1","coreByteScope":"native-core-byte-array-v1","fullStrict":false,"cxxEdition":26})");
    auto summary=Json::parse(R"({"kind":"summary","functions":2,"unsafe":0,"errors":0,"initializedFunctions":2,"initializationPartitions":2,"referenceBindings":1,"closedAliasReads":2,"typeIdentityChecks":3,"lookupIdentityChecks":2,"conversionChecks":2,"selectedCallChecks":1,"templateInstanceChecks":1,"templateCallChecks":1,"templateInstanceReuses":0,"constraintSelectionChecks":1,"specializationChecks":1,"normalizedConstraintSelectionChecks":1,"constantValueChecks":2,"constantCallChecks":1,"editionFeatureChecks":1,"sourceFunctionsChecked":3,"constantOnlyFunctions":1,"loopProofChecks":1,"controlTransferChecks":1,"cfgNodes":3,"cfgEdges":2,"cfgWorkSteps":3,"cfgEdgeWorkSteps":2,"cfgRounds":1,"cfgBlocks":2,"cfgInstructions":2,"cfgScheduleNodeSteps":5,"cfgScheduleEdgeSteps":2,"objectLayoutChecks":1,"objectLifetimeChecks":1,"memberAccessChecks":2,"objectCallChecks":0,"objectMemoryRegions":2,"objectFieldReads":1,"objectFieldWrites":1,"unionLayoutChecks":0,"unionLifetimeChecks":0,"unionReadChecks":0,"unionWriteChecks":0,"unionMergeChecks":0,"unionPhysicalRegions":0,"arrayAliasChecks":0,"arrayLayoutChecks":0,"arrayLifetimeChecks":0,"arrayBoundsChecks":0,"arrayReadChecks":0,"arrayWriteChecks":0,"arrayPhysicalRegions":0,"byteReadChecks":0,"byteWriteChecks":0,"bytePhysicalRegions":0,"sdkInertTypeAliasChecks":0,"sdkHeaderInputs":0,"machineFunctions":2,"machineInstructions":5,"machineCodeBytes":12,"machineBranchChecks":1,"machineRelocationChecks":0,"machineSectionChecks":3,"machineSymbolChecks":2,"machineMirInstructions":6,"machinePrunedFunctions":0,"objectBytes":512,"validatedMachine":true,"validatedObject":true,"abiFunctions":2,"abiCalls":1,"abiParameterChecks":2,"abiReturnChecks":2,"abiRegisterArguments":2,"abiStackArguments":0,"abiStackArgumentBytes":0,"abiSymbolChecks":2,"abiMangledSymbols":1,"abiCLinkageSymbols":1,"validatedABI":true,"runtimeFunctionChecks":2,"runtimeCallChecks":1,"noexceptFunctionChecks":0,"noexceptExpressionChecks":0,"integerRuleFunctions":2,"integerRuleChecks":3,"integerRuleProved":3,"integerRuleWorkSteps":5,"integerRuleStateCells":2,"sharedLoanChecks":1,"exclusiveLoanChecks":1,"lexicalLoanEnds":2,"mutableAliasWrites":1,"validatedLowIR":true,"accepted":true})");
    auto rows=[](const Json& p,const Json& s){return p.dump()+"\n"+s.dump()+"\n";};
    assert(admit(rows(policy,summary)));
    assert(!admit(""));
    assert(!admit(policy.dump()));
    assert(!admit(rows(policy,summary)+"{}\n"));
    assert(!admit(policy.dump()+"\n{broken"));
    assert(!admit(string(1024*1024+1,'x')));
    auto bad_policy=[&](const char* key,auto value){auto p=policy;p[key]=value;assert(!admit(rows(p,summary)));};
    bad_policy("schema","cxc.safety.v1");bad_policy("backend","gcc");bad_policy("frontend","other");
    bad_policy("mode",0);bad_policy("scope","full");bad_policy("scope","native-scalar-scope-v1");bad_policy("scope","native-borrow-scope-v1");bad_policy("scope","native-types-scope-v1");bad_policy("scope","native-conversion-scope-v1");bad_policy("scope","native-template-scope-v1");bad_policy("scope","native-constraint-scope-v1");bad_policy("scope","native-constant-scope-v1");bad_policy("scope","native-language-edition-scope-v1");bad_policy("scope","native-cfg-scope-v1");bad_policy("scope","native-object-scope-v1");bad_policy("scope","native-machine-scope-v1");bad_policy("fullStrict",true);
    bad_policy("rulesScope","unknown");bad_policy("rulesScope",false);
    for(const auto* scope:{"coreUnionScope","coreArrayScope","coreByteScope"}) {
        bad_policy(scope,"unknown");
        auto missing=policy;missing.erase(scope);assert(!admit(rows(missing,summary)));
    }
    auto omitted_rules=policy;omitted_rules.erase("rulesScope");assert(!admit(rows(omitted_rules,summary)));
    bad_policy("cxxEdition",23);bad_policy("cxxEdition","26");bad_policy("cxxEdition",99);
    auto missing_edition=policy;missing_edition.erase("cxxEdition");
    assert(!admit(rows(missing_edition,summary)));
    auto edition29=policy;edition29["cxxEdition"]=29;
    assert(native_runtime_strict_report(rows(edition29,summary),29));
    assert(!admit(rows(edition29,summary)));
    auto bad_summary=[&](const char* key,auto value){auto t=summary;t[key]=value;assert(!admit(rows(policy,t)));};
    bad_summary("errors",1);bad_summary("unsafe",1);bad_summary("accepted",false);
    bad_summary("initializedFunctions",1);bad_summary("functions",0);bad_summary("functions","2");
    bad_summary("referenceBindings",0);bad_summary("closedAliasReads","2");
    bad_summary("typeIdentityChecks","3");bad_summary("lookupIdentityChecks",-1);
    bad_summary("conversionChecks","2");bad_summary("selectedCallChecks",-1);
    bad_summary("templateInstanceChecks","1");bad_summary("templateCallChecks",-1);
    bad_summary("templateInstanceReuses",false);bad_summary("constraintSelectionChecks","1");bad_summary("specializationChecks",-1);
    bad_summary("normalizedConstraintSelectionChecks",false);bad_summary("constantValueChecks","2");bad_summary("constantCallChecks",-1);
    bad_summary("editionFeatureChecks",false);bad_summary("sourceFunctionsChecked",2);bad_summary("sourceFunctionsChecked",1);bad_summary("constantOnlyFunctions",0);
    bad_summary("loopProofChecks","1");bad_summary("controlTransferChecks",-1);
    bad_summary("cfgNodes",1);bad_summary("cfgWorkSteps",2);bad_summary("cfgEdges",false);
    bad_summary("cfgEdgeWorkSteps",-1);bad_summary("cfgRounds",false);bad_summary("cfgBlocks","2");bad_summary("cfgInstructions",-1);
    bad_summary("cfgScheduleNodeSteps",0);bad_summary("cfgScheduleEdgeSteps",-1);
    bad_summary("objectLayoutChecks","1");bad_summary("objectLifetimeChecks",-1);
    bad_summary("memberAccessChecks",false);bad_summary("objectCallChecks",-1);
    bad_summary("objectMemoryRegions","2");bad_summary("objectFieldReads",-1);bad_summary("objectFieldWrites",false);
    bad_summary("objectLayoutChecks",0);bad_summary("objectLifetimeChecks",0);
    // Exact S34 physical array regions are not class object lifetimes.
    auto array=summary;
    array["objectLayoutChecks"]=0;array["objectLifetimeChecks"]=0;
    array["objectMemoryRegions"]=16;array["arrayPhysicalRegions"]=16;
    array["arrayLayoutChecks"]=1;array["arrayLifetimeChecks"]=1;
    array["arrayAliasChecks"]=5;array["arrayBoundsChecks"]=2;
    array["arrayReadChecks"]=1;array["arrayWriteChecks"]=1;
    assert(admit(rows(policy,array)));
    auto bad_region=[&](const Json& good,const char* key,auto value){
        auto bad=good;bad[key]=value;assert(!admit(rows(policy,bad)));
    };
    bad_region(array,"arrayLayoutChecks",0);
    bad_region(array,"arrayLifetimeChecks",0);
    bad_region(array,"arrayBoundsChecks",1);
    bad_region(array,"arrayBoundsChecks",3);
    bad_region(array,"arrayReadChecks",3);
    bad_region(array,"arrayWriteChecks",std::uint64_t(-1));
    bad_region(array,"arrayPhysicalRegions",17);
    bad_region(array,"arrayPhysicalRegions",15); // unproved ordinary residual
    bad_region(array,"unionPhysicalRegions",1); // overlapping total
    bad_region(array,"bytePhysicalRegions",17);
    bad_region(array,"byteReadChecks",2);
    auto byte=array;byte["bytePhysicalRegions"]=16;byte["byteReadChecks"]=1;byte["byteWriteChecks"]=1;
    assert(admit(rows(policy,byte)));
    auto active=summary;active["objectLayoutChecks"]=0;active["objectLifetimeChecks"]=0;
    active["objectMemoryRegions"]=1;active["unionPhysicalRegions"]=1;
    active["unionLayoutChecks"]=1;active["unionLifetimeChecks"]=1;
    active["unionReadChecks"]=1;active["unionWriteChecks"]=1;
    assert(admit(rows(policy,active)));
    bad_region(active,"unionLayoutChecks",0);
    bad_region(active,"unionLifetimeChecks",0);
    auto inconsistent_union=active;
    inconsistent_union["objectMemoryRegions"]=2;
    inconsistent_union["unionPhysicalRegions"]=2;
    assert(!admit(rows(policy,inconsistent_union))); // two physical regions, one checked lifetime
    auto mixed=array;mixed["objectMemoryRegions"]=18;
    mixed["unionPhysicalRegions"]=1;mixed["unionLayoutChecks"]=1;mixed["unionLifetimeChecks"]=1;
    mixed["objectLayoutChecks"]=1;mixed["objectLifetimeChecks"]=1;
    assert(admit(rows(policy,mixed)));
    bad_region(mixed,"objectLifetimeChecks",0);
    bad_summary("validatedMachine",false);bad_summary("validatedMachine","true");
    bad_summary("validatedObject",false);bad_summary("validatedObject",1);
    bad_summary("machineFunctions",0);bad_summary("machineFunctions",3);
    bad_summary("machineInstructions",1);bad_summary("machineCodeBytes",4);
    bad_summary("machineMirInstructions",0);bad_summary("machineSectionChecks",0);
    bad_summary("machineSymbolChecks",1);bad_summary("objectBytes",11);
    bad_summary("machineBranchChecks",-1);bad_summary("machineRelocationChecks",false);
    bad_summary("machinePrunedFunctions","0");
    bad_summary("validatedABI",false);bad_summary("validatedABI","true");
    bad_summary("abiFunctions",1);bad_summary("abiFunctions",3);bad_summary("abiSymbolChecks",1);
    bad_summary("abiParameterChecks",1);bad_summary("abiRegisterArguments",3);bad_summary("abiStackArguments",1);
    bad_summary("abiStackArgumentBytes",1);bad_summary("abiMangledSymbols",3);bad_summary("abiCLinkageSymbols",2);
    bad_summary("abiReturnChecks",1);bad_summary("abiCalls",-1);
    auto stack=summary;stack["abiParameterChecks"]=9;stack["abiRegisterArguments"]=6;
    stack["abiStackArguments"]=3;stack["abiStackArgumentBytes"]=24;
    assert(admit(rows(policy,stack)));
    auto stack_bad=stack;stack_bad["abiStackArgumentBytes"]=16;assert(!admit(rows(policy,stack_bad)));
    bad_summary("runtimeFunctionChecks",-1);bad_summary("runtimeCallChecks","1");
    bad_summary("noexceptFunctionChecks",false);bad_summary("noexceptExpressionChecks",-1);
    bad_summary("integerRuleFunctions",3);bad_summary("integerRuleChecks",2);bad_summary("integerRuleProved",4);
    bad_summary("integerRuleWorkSteps",0);bad_summary("integerRuleStateCells",-1);
    bad_summary("sharedLoanChecks",false);bad_summary("exclusiveLoanChecks",0);bad_summary("lexicalLoanEnds","2");bad_summary("mutableAliasWrites",-1);
    bad_summary("validatedLowIR",false);bad_summary("validatedLowIR","true");
    for(const auto* counter:{"typeIdentityChecks","lookupIdentityChecks","conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses","constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks","constantValueChecks","constantCallChecks","editionFeatureChecks","sourceFunctionsChecked","constantOnlyFunctions","loopProofChecks","controlTransferChecks","cfgNodes","cfgEdges","cfgWorkSteps","cfgEdgeWorkSteps","cfgRounds","cfgBlocks","cfgInstructions","cfgScheduleNodeSteps","cfgScheduleEdgeSteps","objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks","objectMemoryRegions","objectFieldReads","objectFieldWrites","unionLayoutChecks","unionLifetimeChecks","unionReadChecks","unionWriteChecks","unionMergeChecks","unionPhysicalRegions","arrayAliasChecks","arrayLayoutChecks","arrayLifetimeChecks","arrayBoundsChecks","arrayReadChecks","arrayWriteChecks","arrayPhysicalRegions","byteReadChecks","byteWriteChecks","bytePhysicalRegions","sdkInertTypeAliasChecks","sdkHeaderInputs","machineFunctions","machineInstructions","machineCodeBytes","machineBranchChecks","machineRelocationChecks","machineSectionChecks","machineSymbolChecks","machineMirInstructions","machinePrunedFunctions","objectBytes","abiFunctions","abiCalls","abiParameterChecks","abiReturnChecks","abiRegisterArguments","abiStackArguments","abiStackArgumentBytes","abiSymbolChecks","abiMangledSymbols","abiCLinkageSymbols","runtimeFunctionChecks","runtimeCallChecks","noexceptFunctionChecks","noexceptExpressionChecks","integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells","sharedLoanChecks","exclusiveLoanChecks","lexicalLoanEnds","mutableAliasWrites","validatedABI","validatedMachine","validatedObject","validatedLowIR"}) {
        auto omitted=summary;omitted.erase(counter);
        assert(!admit(rows(policy,omitted)));
    }
    auto incomplete=summary;incomplete.erase("closedAliasReads");
    assert(!admit(rows(policy,incomplete)));
    auto scalar=summary;scalar["referenceBindings"]=0;scalar["closedAliasReads"]=0;
    for(const auto* counter:{"objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks","objectMemoryRegions","objectFieldReads","objectFieldWrites"})scalar[counter]=0;
    for(const auto* counter:{"integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells","sharedLoanChecks","exclusiveLoanChecks","lexicalLoanEnds","mutableAliasWrites"})scalar[counter]=0;
    assert(admit(rows(policy,scalar)));
    // Actual no-candidate scalar report has zero integer solver work.
    // A partially populated zero-function receipt contradicts that scope.
    for(const auto* counter:{"integerRuleFunctions","integerRuleWorkSteps","integerRuleStateCells"}){
        auto contradictory=scalar;contradictory[counter]=1;assert(!admit(rows(policy,contradictory)));
    }
    auto contradictory=scalar;contradictory["integerRuleChecks"]=1;contradictory["integerRuleProved"]=1;
    assert(!admit(rows(policy,contradictory)));
    // Actual-shaped negative diagnostics: admitted to the diagnostic channel,
    // never accepted as safety evidence or an object.
    auto rejected=summary;rejected["accepted"]=false;rejected["errors"]=1;
    auto finding=Json::parse(R"({"kind":"diagnostic","code":"CX2004","file":"main.cpp","line":4,"column":12,"message":"reference escapes automatic owner","unsupported":false})");
    auto failure=[&](const Json& d,const Json& summary){return policy.dump()+"\n"+d.dump()+"\n"+summary.dump()+"\n";};
    auto evidence=inspect(failure(finding,rejected));
    assert(evidence && evidence->at("diagnostics").at(0)==finding);
    assert(!admit(failure(finding,rejected)));
    assert(!inspect(failure(finding,summary)));
    auto contradiction=rejected;contradiction["errors"]=2;
    assert(!inspect(failure(finding,contradiction)));
    auto bad=finding;bad.erase("column");assert(!inspect(failure(bad,rejected)));
    bad=finding;bad["line"]="4";assert(!inspect(failure(bad,rejected)));
    bad=finding;bad["unsupported"]="false";assert(!inspect(failure(bad,rejected)));
    assert(!inspect(rows(policy,rejected)));
    auto arithmetic_rejection=rejected;arithmetic_rejection["integerRuleChecks"]=3;arithmetic_rejection["integerRuleProved"]=2;
    auto arithmetic_finding=finding;arithmetic_finding["code"]="CX3009";arithmetic_finding["unsupported"]=true;
    assert(inspect(failure(arithmetic_finding,arithmetic_rejection)));assert(!admit(failure(arithmetic_finding,arithmetic_rejection)));
    auto partial=rejected;partial["sourceFunctionsChecked"]=1;partial["validatedLowIR"]=false;partial["validatedMachine"]=false;partial["validatedObject"]=false;partial["validatedABI"]=false;
    assert(inspect(failure(finding,partial)));
    assert(!admit(failure(finding,partial)));
    assert(!inspect(failure(finding,rejected)+"{}\n"));

    if(argc==5) {
        auto raw=[](const char* name) {
            std::ifstream input(name,std::ios::binary);
            return string(std::istreambuf_iterator<char>(input),{});
        };
        const auto positive=raw(argv[1]);const int edition=std::stoi(argv[2]);
        const auto rejected_raw=raw(argv[3]);const int negative_edition=std::stoi(argv[4]);
        const auto accepted=native_runtime_strict_report(positive,edition);
        assert(accepted);
        auto negative=native_runtime_strict_evidence(rejected_raw,negative_edition);
        assert(negative && !negative->at("summary").at("accepted").get<bool>() && !negative->at("diagnostics").empty());
        assert(!native_runtime_strict_report(rejected_raw,negative_edition));
        string crlf;
        for(char c:positive){if(c=='\n')crlf+='\r';crlf+=c;}
        assert(native_runtime_strict_report(crlf,edition)==accepted);
        auto unterminated=positive;unterminated.pop_back();
        assert(!native_runtime_strict_evidence(unterminated,edition));
        assert(!native_runtime_strict_evidence(positive+"\n",edition));
        auto raw_nul=positive;raw_nul.insert(raw_nul.find('\n'),1,'\0');
        assert(!native_runtime_strict_evidence(raw_nul,edition));
        auto escaped=rejected_raw;const auto message=escaped.find("\"message\":\"");
        assert(message!=string::npos);
        escaped.insert(message+11,"\\u0000");
        const auto escaped_result=native_runtime_strict_evidence(escaped,negative_edition);
        assert(escaped_result && !escaped_result->at("summary").at("accepted").get<bool>());
        const auto& decoded=escaped_result->at("diagnostics").at(0).at("message").get_ref<const string&>();
        assert(!decoded.empty() && decoded.front()=='\0');
        assert(!native_runtime_strict_report(escaped,negative_edition));
    } else if(argc==3) {
        std::ifstream input(argv[1],std::ios::binary);
        const string raw(std::istreambuf_iterator<char>(input),{});
        assert(native_runtime_strict_report(raw,std::stoi(argv[2])));
    } else assert(argc==1);
}
