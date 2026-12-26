// SPDX-License-Identifier: Apache-2.0
#include "../src/native_cpp2_profile.hpp"
#include <cassert>

int main() {
    using namespace cx;
    const Path cwd("/task"),source("/task/main.cpp2"),object("/task/obj/main.o");
    const auto receipt=Json::parse(R"({"schema":"cxc.native-cpp2.v1","scope":"native-cpp2-scalar-v1","accepted":true,"source":"main.cpp2","object":"/task/obj/main.o","cxxEdition":26,"strict":true,"sourceBytes":80,"generatedBytes":65,"tokens":28,"functions":2,"parameters":1,"statements":3,"exactMappedTokens":20,"syntheticTokens":7,"mappedCopiedBytes":40,"mappedAnchoredBytes":15,"unmappedBytes":10,"mapSegments":22,"objectBytes":2048})");
    auto admit=[&](const Json& value) {
        return native_cpp2_fact_matches(value,cwd,source,object,26,true,80,2048);
    };
    assert(admit(receipt));
    assert(native_cpp2_report(receipt.dump(),cwd,source,object,26,true,80,2048)==receipt);
    auto bad=[&](const char* key,auto value){auto r=receipt;r[key]=value;assert(!admit(r));};
    bad("schema","other");bad("scope","cppfront");bad("accepted",false);
    bad("source","generated.cpp");bad("object","/task/obj/other.o");
    bad("strict",false);bad("cxxEdition",23);bad("sourceBytes",79);bad("objectBytes",2047);
    bad("tokens",0);bad("tokens",32769);bad("functions",0);bad("functions",257);
    bad("parameters",29);bad("statements",29);bad("exactMappedTokens",29);
    bad("mapSegments",0);bad("mapSegments",66);bad("mappedCopiedBytes",66);
    bad("mappedAnchoredBytes",26);bad("unmappedBytes",9);bad("unmappedBytes",std::uint64_t(-1));
    bad("syntheticTokens",-1);bad("tokens","28");
    for(const char* key:{"scope","source","object","strict","tokens","parameters","statements","functions",
                         "syntheticTokens","exactMappedTokens","mappedCopiedBytes","mappedAnchoredBytes","unmappedBytes",
                         "sourceBytes","generatedBytes","mapSegments","objectBytes","accepted","cxxEdition"}) {
        auto r=receipt;r.erase(key);assert(!admit(r));
    }
    assert(!native_cpp2_report("{\"scope\":\"bad\","+receipt.dump().substr(1),cwd,source,object,26,true,80,2048));
    assert(!native_cpp2_report(string(native_cpp2_report_limit+1,'x'),cwd,source,object,26,true,80,2048));
    auto ordinary=receipt;ordinary["strict"]=false;
    assert(native_cpp2_fact_matches(ordinary,cwd,source,object,26,false,80,2048));
    assert(!admit(ordinary));
    const auto deps=Json::parse(R"({"complete":true,"cacheable":true,"volatileTime":false,"resourceEmbed":false,"inputs":[{"path":"/task/main.cpp2","bytes":80}],"inputBytes":80,"inputIdentities":1,"includeProbes":[],"probeAttempts":0})");
    assert(native_cpp2_dependency_matches(deps,source,80));
    auto bad_deps=deps;bad_deps["complete"]=false;assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    bad_deps=deps;bad_deps["cacheable"]=false;assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    bad_deps=deps;bad_deps["inputs"][0]["path"]="/task/generated.cpp";assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    bad_deps=deps;bad_deps["inputs"].push_back(Json{{"path","/task/extra.hpp"},{"bytes",1}});
    assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    bad_deps=deps;bad_deps["inputBytes"]=81;assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    bad_deps=deps;bad_deps["includeProbes"].push_back(Json{{"path","/task/missing"},{"opened",false}});
    assert(!native_cpp2_dependency_matches(bad_deps,source,80));
    assert(native_cpp2_capability(Json{{"capabilities",{{"cpp2FrontendScope","native-cpp2-scalar-v1"}}}}));
    assert(!native_cpp2_capability(Json{{"capabilities",Json::object()}}));
    assert(native_cpp2_source(source)&&!native_cpp2_source("/task/generated.cpp"));
    assert(native_cpp2_sidecar(object)==Path("/task/obj/main.o.native-cpp2.json"));
}
