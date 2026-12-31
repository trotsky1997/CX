// SPDX-License-Identifier: Apache-2.0
#include "../src/native_lowered_impact.hpp"
#include "native_production_facts.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace cx;
using definition_impact::lowered;
void verify(bool ok,int line) {
    if(ok)return;
    std::cerr<<"invalid lowered changes at line "<<line<<"\n"<<std::flush;
    throw std::runtime_error("invalid lowered changes");
}
#define check(expr) verify((expr),__LINE__)

Json row(const string& name,const Strings& calls={},unsigned indirect=0) {
    return {{"name",name},{"interfaceSha256",string(64,'a')},{"definitionSha256",string(64,'b')},
            {"callees",calls},{"indirectCalls",indirect}};
}
Json report(Json rows) {
    return {{"loweredDefinitions",{{"schema","cxc.native-lowered-definitions.v1"},
        {"scope","pre-optimization-lowir"},{"reusable",false},{"complete",true},{"reason","observed"},
        {"functions",std::move(rows)}}}};
}
void verify_reason(const Json& result,const string& reason) {
    check(result.at("scope")=="pre-optimization-lowir"&&result.at("reusable")==false);
    check(result.at("reason")==reason&&result.at("indirectCalls").is_boolean());
    check(result.at("changes").is_array()&&result.at("behavior").is_array());
    if(reason!="observed-change")check(result.at("changes").empty()&&result.at("behavior").empty());
}
bool has(const Json& array,const string& name,const string& key,const string& value) {
    for(const auto& entry:array)if(entry.at("name")==name&&entry.at(key)==value)return true;
    return false;
}

void changes() {
    const auto old=report(Json::array({row("a",{"b"}),row("b",{"a","leaf"}),row("leaf",{"extern"},1),
                                       row("sibling",{"other"})}));
    verify_reason(lowered(old,{}),"no-compatible-history");
    verify_reason(lowered(old,old),"no-observed-change");
    auto now=old;
    auto& leaf=now["loweredDefinitions"]["functions"][2];
    leaf["interfaceSha256"]=string(64,'c');
    leaf["definitionSha256"]=string(64,'d');
    leaf["callees"]=Json::array({"outside"});
    auto diff=lowered(now,old);
    verify_reason(diff,"observed-change");
    check(diff["indirectCalls"]==true&&diff["changes"].size()==3&&diff["behavior"].size()==3);
    for(const auto* kind:{"interface","definition","calls"})check(has(diff["changes"],"leaf","kind",kind));
    check(has(diff["behavior"],"a","via","b")&&has(diff["behavior"],"b","via","leaf"));
    check(has(diff["behavior"],"leaf","via","leaf"));
    now=old;
    now["loweredDefinitions"]["functions"][2]["indirectCalls"]=0u;
    diff=lowered(now,old);
    check(diff.at("indirectCalls")==true&&diff.at("changes").size()==1&&has(diff.at("changes"),"leaf","kind","calls"));
    const auto external=report(Json::array({row("a",{"b"}),row("b",{"a","leaf"}),row("sibling",{"other"})}));
    diff=lowered(external,old);
    check(diff.at("changes").size()==1&&has(diff.at("changes"),"leaf","kind","removed"));
    check(diff.at("behavior").size()==2&&has(diff.at("behavior"),"b","via","leaf"));
    diff=lowered(old,external);
    check(diff.at("changes").size()==1&&has(diff.at("changes"),"leaf","kind","added"));
    check(diff.at("behavior").size()==3&&has(diff.at("behavior"),"a","via","b"));
}

void malformed() {
    const auto original=report(Json::array({row("f",{"a","b"}),row("g")}));
    const auto invalid=[&](const Json& doc) {
        verify_reason(lowered(doc,original),"invalid-lowered-definitions");
        verify_reason(lowered(original,doc),"invalid-lowered-definitions");
    };
    const auto bad=[&](const char* key,Json value) {
        auto altered=original;
        altered["loweredDefinitions"]["functions"][0][key]=std::move(value);
        invalid(altered);
    };
    for(const auto* value:{"","x\n","g","h"})bad("name",value);
    bad("name",string(1025,'x'));
    bad("name",string("x\0y",3));
    bad("name",string(1,'\x7f'));
    bad("name",string(1,'\x80'));
    bad("callees",Json::array({"b","a"}));
    bad("callees",Json::array({"x","x"}));
    bad("callees",Json::array({""}));
    bad("callees",Json::array({string(1025,'s')}));
    bad("interfaceSha256",string(64,'A'));
    bad("definitionSha256",string(63,'0'));
    bad("indirectCalls",true);
    bad("indirectCalls",0.0);
    bad("indirectCalls",-1);
    bad("indirectCalls",1048577u);
    auto altered=original;
    altered["loweredDefinitions"]["reusable"]=true;
    invalid(altered);
    altered=original;
    altered["loweredDefinitions"]["reason"]="ambiguous-symbol";
    invalid(altered);
    altered["loweredDefinitions"]["complete"]=false;
    invalid(altered);
    altered["loweredDefinitions"]["functions"]=Json::array();
    for(const auto* reason:{"observation-budget","unavailable-lowering","ambiguous-symbol"}) {
        altered["loweredDefinitions"]["reason"]=reason;
        verify_reason(lowered(original,altered),reason);
        verify_reason(lowered(altered,original),reason);
    }
    altered["loweredDefinitions"]["reason"]="observed";
    invalid(altered);
    verify_reason(lowered(original,Json::object()),"missing-lowered-definitions");
}

void limits() {
    Json rows=Json::array();
    const Strings external={"a","b","c","d","e","f","g",string(1024,'h')};
    for(unsigned i=0;i<4096;++i)rows.push_back(row(std::to_string(10000+i),external,1048576u));
    auto full=report(std::move(rows));
    const auto empty=report(Json::array());
    verify_reason(lowered(full,{}),"no-compatible-history");
    verify_reason(lowered(full,empty),"comparison-budget");
    auto& last=full["loweredDefinitions"]["functions"].at(4095);
    last["callees"].push_back("z");
    verify_reason(lowered(full,{}),"invalid-lowered-definitions");
    last["callees"]=Json::array();
    for(unsigned i=4096;i<12288;++i)
        full["loweredDefinitions"]["functions"].push_back(row(std::to_string(10000+i)));
    verify_reason(lowered(full,{}),"no-compatible-history");
    full["loweredDefinitions"]["functions"].push_back(row("z"));
    verify_reason(lowered(full,{}),"invalid-lowered-definitions");
    auto longest=report(Json::array({row(string(1024,'a'))}));
    verify_reason(lowered(longest,longest),"no-observed-change");
}

// The CXC companion test creates these files from the actual Cpp2 source
// map and a linked client. A bounded frontend walk can still have a complete
// pre-optimization graph, so the two completeness flags stay independent.
void production(const string& folder) {
    auto input=[&](const string& label) {
        std::ifstream file(folder+"/"+label+".impact.json",std::ios::binary);
        check(file.good());
        auto parsed=native_production_json(string(std::istreambuf_iterator<char>(file),{}));
        check(parsed.has_value());
        check(parsed->at("schema")=="cxc.native-impact-facts.v1"&&parsed->at("accepted")==true);
        check(parsed->at("safety")=="ordinary-native"&&parsed->at("target")=="linux-x64");
        check(parsed->at("work").at("truncated")==true&&parsed->at("definitionFacts").at("complete")==false);
        return std::move(*parsed);
    };
    const auto caller=input("caller");
    auto compare=[&](const string& label,const string& reason) {
        auto result=lowered(input(label),caller);
        verify_reason(result,reason);
        check(result.at("indirectCalls")==true);
        std::cout<<label<<" "<<result.dump()<<"\n";
        return result;
    };
    compare("position","no-observed-change");
    const auto body=compare("body","observed-change");
    check(body.at("changes").size()==1&&has(body.at("changes"),"step_one","kind","definition"));
    check(body.at("behavior").size()==3&&has(body.at("behavior"),"twice","via","step_one")
          &&has(body.at("behavior"),"main","via","twice"));
    const auto signature=compare("signature","observed-change");
    check(has(signature.at("changes"),"widen","kind","interface"));
    const auto macro=compare("macro","observed-change");
    check(macro.at("changes").size()==2&&has(macro.at("changes"),"twice","kind","calls")
          &&has(macro.at("changes"),"twice","kind","definition")&&has(macro.at("behavior"),"main","via","twice"));
    const auto mapper=input("map");
    const auto pivot=lowered(input("pivot"),mapper);
    verify_reason(pivot,"observed-change");
    check(pivot.at("changes").size()==1&&pivot.at("changes").at(0).at("kind")=="definition");
    auto method=[&](const string& name) {
        const auto fragment="NativeCpp2SourceMap"+std::to_string(name.size())+name+"E";
        for(const auto& row:mapper.at("loweredDefinitions").at("functions")) {
            const auto& symbol=row.at("name").get_ref<const string&>();
            if(symbol.find(fragment)!=string::npos)return symbol;
        }
        throw std::runtime_error("missing production method");
    };
    const auto segment=method("segment");
    check(pivot.at("changes").at(0).at("name")==segment);
    check(has(pivot.at("behavior"),method("point"),"via",segment)
          &&has(pivot.at("behavior"),method("copied_range"),"via",segment));
    std::cout<<"pivot "<<pivot.dump()<<"\n";
    verify_reason(lowered(input("over"),caller),"observation-budget");
}
} // namespace

int main(int argc,char** argv) {
    if(argc==1) {
        changes();
        malformed();
        limits();
    } else {
        check(argc==2);
        production(argv[1]);
    }
    std::cout<<"lowered definition comparison passed\n";
    return 0;
}
