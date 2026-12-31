// SPDX-License-Identifier: Apache-2.0
// Read the actual CXC native_s40blood_definition_facts_cli.py observations.
#include "../src/native_definition_impact.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <iostream>

int main(int argc,char** argv) {
    using namespace cx;
    using definition_impact::compare;
    assert(argc==2);
    auto report=[&](string name) {
        std::ifstream input(string(argv[1])+"/"+name+".typed.json",std::ios::binary);
        assert(input);
        auto json=native_production_json(string(std::istreambuf_iterator<char>(input),{}));
        assert(json);
        return *json;
    };
    const auto original=report("original"),body=report("body"),overload=report("overload");
    assert(compare(original,{})["scope"]=="translation-unit");
    assert(compare(original,original)["recheck"].empty());
    const auto change=compare(body,original);
    std::cout<<change.dump()<<"\n"<<std::flush;
    assert(change["scope"]=="definitions"&&change["recheck"].size()==1);
    assert(change["recheck"][0]["definition"]=="::ledger::adjust(int)");
    assert(change["behavior"].size()==3);
    assert(compare(original,body)["recheck"]==change["recheck"]);
    const auto signature=compare(report("signature"),original);
    assert(signature["removed"].size()==1&&signature["recheck"].size()==2);
    const auto binding=compare(overload,report("declared-later"));
    assert(binding["scope"]=="definitions"&&binding["recheck"].size()==1);
    assert(binding["recheck"][0]["definition"]=="::ledger::apply(int)");
    assert(compare(report("default"),original)["scope"]=="translation-unit");
    const auto invalid=[&](auto mutate) {
        auto doc=body;
        mutate(doc["definitionFacts"]);
        assert(compare(doc,original)["scope"]=="translation-unit");
        assert(compare(original,doc)["scope"]=="translation-unit");
    };
    invalid([](Json& d){d["definitions"][0]["identity"]="::other(int)";});
    invalid([](Json& d){d["definitions"][1]["entityId"]=d["definitions"][0]["entityId"];});
    invalid([](Json& d){d["calls"][0]["callee"]="::missing(int)";});
    invalid([](Json& d){d["calls"][0]["candidates"]=Json::array();});
    invalid([](Json& d){d["overloadSets"][0]["sha256"]=string(64,'0');});
    invalid([](Json& d){d["calls"][0]["argumentCount"]=false;});
    invalid([](Json& d){d["calls"].erase(d["calls"].begin());});
    invalid([](Json& d){d["calls"][0]["identity"]=d["calls"][1]["identity"];});
    invalid([](Json& d){d["calls"][0]["lookup"]="::other";});
    invalid([](Json& d){d["calls"][0]["identity"]=d["calls"][0]["caller"].get<string>()+"#return.arg01";});
    invalid([](Json& d){d["calls"][0]["identity"]=d["calls"][0]["caller"].get<string>()+"#returnevil";});
    invalid([](Json& d){d["calls"][0]["candidates"].push_back(d["calls"][0]["callee"].get<string>());});
    using definition_impact::call_path;
    assert(call_path("f","f#return.condition.lhs.arg31.operand.rhs.then.else.arg0"));
    for(const auto& suffix:{"arg32","arg-1","",".","arg","arg2.extra","arg0."})
        assert(!call_path("f",string("f#return.")+suffix));
}
