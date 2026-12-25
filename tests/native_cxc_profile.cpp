// SPDX-License-Identifier: Apache-2.0
#include "../src/native_cxc_profile.hpp"
#include <cassert>
#include <fstream>
int main(int argc, char** argv) {
    using namespace cx;
    auto admit=[](std::string_view data){return native_cfg_strict_report(data,26);};
    auto inspect=[](std::string_view data){return native_cfg_strict_evidence(data,26);};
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
    assert(valid && valid->version=="0.1.0" && valid->triple=="x86_64-linux");
    assert(!native_cxc_identity(identity,"linux-arm64"));
    auto invalid=[&](auto path,auto value){auto copy=identity;copy[Json::json_pointer(path)]=value;assert(!native_cxc_identity(copy,"linux-x64"));};
    invalid("/backend","gcc"); invalid("/backendSelection/selected","gcc");
    invalid("/gnuDriver","/usr/bin/g++"); invalid("/inProcess",false);
    invalid("/available",false); invalid("/version",17);
    invalid("/targetSelection/pointerBytes",4); invalid("/targetSelection/status","unknown");
    invalid("/targetSelection/selected","windows");
    identity.erase("gnuDriver"); assert(!native_cxc_identity(identity,"linux-x64"));

    auto profile=Json{{"backend","native"},{"frontend","CXCfronted"},{"safetyFrontend","cxc.native.safety.v1"},{"safetyScope","native-cfg-scope-v1"},{"fullStrict",false}};
    assert(native_cfg_strict_capability(profile));
    auto prior=profile;prior["safetyScope"]="native-scalar-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-borrow-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-types-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-conversion-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-template-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-constraint-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-constant-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    prior["safetyScope"]="native-language-edition-scope-v1";
    assert(!native_cfg_strict_capability(prior));
    profile["fullStrict"]=true;assert(!native_cfg_strict_capability(profile));
    auto policy=Json::parse(R"({"kind":"policy","schema":"cxc.native.safety.v1","mode":1,"backend":"native","frontend":"CXCfronted","scope":"native-cfg-scope-v1","fullStrict":false,"cxxEdition":26})");
    auto summary=Json::parse(R"({"kind":"summary","functions":2,"unsafe":0,"errors":0,"initializedFunctions":2,"initializationPartitions":2,"referenceBindings":1,"closedAliasReads":2,"typeIdentityChecks":3,"lookupIdentityChecks":2,"conversionChecks":2,"selectedCallChecks":1,"templateInstanceChecks":1,"templateCallChecks":1,"templateInstanceReuses":0,"constraintSelectionChecks":1,"specializationChecks":1,"normalizedConstraintSelectionChecks":1,"constantValueChecks":2,"constantCallChecks":1,"editionFeatureChecks":1,"sourceFunctionsChecked":3,"constantOnlyFunctions":1,"loopProofChecks":1,"controlTransferChecks":1,"cfgNodes":3,"cfgEdges":2,"cfgWorkSteps":3,"cfgEdgeWorkSteps":2,"cfgRounds":1,"cfgBlocks":2,"cfgInstructions":2,"validatedLowIR":true,"accepted":true})");
    auto rows=[](const Json& p,const Json& s){return p.dump()+"\n"+s.dump()+"\n";};
    assert(admit(rows(policy,summary)));
    assert(!admit(""));
    assert(!admit(policy.dump()));
    assert(!admit(rows(policy,summary)+"{}\n"));
    assert(!admit(policy.dump()+"\n{broken"));
    assert(!admit(string(1024*1024+1,'x')));
    auto bad_policy=[&](const char* key,auto value){auto p=policy;p[key]=value;assert(!admit(rows(p,summary)));};
    bad_policy("schema","cxc.safety.v1");bad_policy("backend","gcc");bad_policy("frontend","other");
    bad_policy("mode",0);bad_policy("scope","full");bad_policy("scope","native-scalar-scope-v1");bad_policy("scope","native-borrow-scope-v1");bad_policy("scope","native-types-scope-v1");bad_policy("scope","native-conversion-scope-v1");bad_policy("scope","native-template-scope-v1");bad_policy("scope","native-constraint-scope-v1");bad_policy("scope","native-constant-scope-v1");bad_policy("scope","native-language-edition-scope-v1");bad_policy("fullStrict",true);
    bad_policy("cxxEdition",23);bad_policy("cxxEdition","26");bad_policy("cxxEdition",99);
    auto missing_edition=policy;missing_edition.erase("cxxEdition");
    assert(!admit(rows(missing_edition,summary)));
    auto edition29=policy;edition29["cxxEdition"]=29;
    assert(native_cfg_strict_report(rows(edition29,summary),29));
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
    bad_summary("validatedLowIR",false);bad_summary("validatedLowIR","true");
    for(const auto* counter:{"typeIdentityChecks","lookupIdentityChecks","conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses","constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks","constantValueChecks","constantCallChecks","editionFeatureChecks","sourceFunctionsChecked","constantOnlyFunctions","loopProofChecks","controlTransferChecks","cfgNodes","cfgEdges","cfgWorkSteps","cfgEdgeWorkSteps","cfgRounds","cfgBlocks","cfgInstructions","validatedLowIR"}) {
        auto omitted=summary;omitted.erase(counter);
        assert(!admit(rows(policy,omitted)));
    }
    auto incomplete=summary;incomplete.erase("closedAliasReads");
    assert(!admit(rows(policy,incomplete)));
    auto scalar=summary;scalar["referenceBindings"]=0;scalar["closedAliasReads"]=0;
    assert(admit(rows(policy,scalar)));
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
    auto partial=rejected;partial["sourceFunctionsChecked"]=1;partial["validatedLowIR"]=false;
    assert(inspect(failure(finding,partial)));
    assert(!admit(failure(finding,partial)));
    assert(!inspect(failure(finding,rejected)+"{}\n"));

    if(argc==5) {
        auto raw=[](const char* name) {
            std::ifstream input(name,std::ios::binary);
            return string(std::istreambuf_iterator<char>(input),{});
        };
        assert(native_cfg_strict_report(raw(argv[1]),std::stoi(argv[2])));
        auto negative=native_cfg_strict_evidence(raw(argv[3]),std::stoi(argv[4]));
        assert(negative && !negative->at("summary").at("accepted").get<bool>() && !negative->at("diagnostics").empty());
        assert(!native_cfg_strict_report(raw(argv[3]),std::stoi(argv[4])));
    } else assert(argc==1);
}
