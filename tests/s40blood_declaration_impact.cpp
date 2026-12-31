// SPDX-License-Identifier: Apache-2.0
// Input is the output directory of CXC's native_s40blood_declarations_cli.py.
#include "../src/native_declaration_impact.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace cx;
using definition_impact::declarations;

void verify(bool value,int line) {
    if(!value) {
        std::cerr<<"invalid declaration change explanation at line "<<line<<"\n"<<std::flush;
        throw std::runtime_error("invalid declaration change explanation");
    }
}
#define check(value) verify((value),__LINE__)

Json compare_reports(const Json& after,const std::optional<Json>& before,const string& reason) {
    Json report=declarations(after,before);
    if(report.at("reason")!=reason)
        std::cerr<<after.at("source").get<string>()<<" expected "<<reason<<" got "<<report.dump()<<"\n"<<std::flush;
    check(report.at("reusable")==false&&report.at("scope")=="main-file"&&report.at("reason")==reason);
    check(report.at("changes").is_array()&&report.at("changes").empty()==(reason!="observed-change"));
    return report;
}

std::size_t kinds(const Json& result,const string& kind) {
    std::size_t count=0;
    for(const auto& row:result.at("changes"))if(row.at("kind")==kind)++count;
    return count;
}

void defaults(const Json& after,const Json& before,std::size_t layouts=0) {
    const auto changes=compare_reports(after,before,"observed-change");
    const auto& rows=changes.at("changes");
    check(rows.size()==2+layouts&&kinds(changes,"layout")==layouts&&kinds(changes,"default-argument")==1&&kinds(changes,"default-use")==1);
    const auto& use=rows.at(1+layouts);
    const auto& calls=after.at("declarationObservations").at("calls");
    check(use.at("identity")==calls.at(0).at("identity")&&use.at("after")==calls.at(0).at("usedDefaults"));
    check(use.at("identity")!=calls.at(1).at("identity")&&calls.at(1).at("usedDefaults").empty());
    check(use.at("caller")==calls.at(0).at("caller")&&rows.at(layouts).at("identity")==use.at("callee"));
}

void rejects(const Json& original) {
    const auto bad=[&](auto mutate){
        Json copy=original;
        mutate(copy["declarationObservations"]);
        compare_reports(copy,original,"invalid-observation");
        compare_reports(original,copy,"invalid-observation");
    };
    bad([](Json& x){x["records"][0]["fields"][0]["offsetBits"]=8u;});
    bad([](Json& x){x["records"][1]["constraintHash"]=string(64,'0');});
    bad([](Json& x){x["functions"][1]["identity"]=x["functions"][0]["identity"];});
    bad([](Json& x){x["functions"][1]["defaults"][0]["expressionHash"]=string(64,'f');});
    bad([](Json& x){x["instances"][0]["primary"]=string(64,'f');});
    bad([](Json& x){x["instances"][1]["arguments"]="<short>";});
    bad([](Json& x){x["calls"][0]["usedDefaults"]=Json::array();});
    bad([](Json& x){x["calls"][1]["usedDefaults"]=x["calls"][0]["usedDefaults"];});
    bad([](Json& x){x["calls"][1]["writtenArguments"]=5u;});
    bad([](Json& x){x["calls"][2]["callee"]=string(64,'e');});
    bad([](Json& x){x["calls"][0]["caller"]=false;});
    bad([](Json& x){x["work"]["rowBytes"]=524289u;});
    bad([](Json& x){x["work"]["rowBytes"]=1u;});
    bad([](Json& x){x["records"].erase(x["records"].begin());});
}
} // namespace

int main(int argc,char** argv) {
    using namespace cx;
    check(argc==2);
    const auto read=[&](string tag) {
        std::ifstream file(string(argv[1])+"/"+tag+".impact.json",std::ios::binary);
        check(file.good());
        auto parsed=native_production_json(string(std::istreambuf_iterator<char>(file),{}));
        check(parsed.has_value());
        return *parsed;
    };
    const Json base=read("baseline");
    compare_reports(base,{},"no-compatible-history");
    compare_reports(base,base,"no-observed-change");
    compare_reports(read("shifted"),base,"no-observed-change");
    defaults(read("new_default"),base);
    defaults(base,read("new_default"));
    defaults(read("shape8"),read("shape4"),1);
    const auto explicit_arg=compare_reports(read("explicit"),base,"observed-change");
    check(explicit_arg.at("changes").size()==1&&kinds(explicit_arg,"default-use")==1&&
          explicit_arg.at("changes").at(0).at("after").empty());
    const auto wider=compare_reports(read("wider"),base,"observed-change");
    const auto& layout=wider.at("changes").at(0);
    check(wider.at("changes").size()==1&&layout.at("kind")=="layout"&&layout.at("beforeSize")==8&&
          layout.at("afterSize")==16&&layout.at("fields").size()==1);
    const auto& field=layout.at("fields").at(0);
    check(field.at("index")==1&&field.at("before").at("name")=="width"&&
          field.at("before").at("offsetBits")==32&&field.at("after").at("offsetBits")==64);
    const auto constraint=compare_reports(read("requires_edit"),base,"observed-change");
    check(kinds(constraint,"constraint")==1&&kinds(constraint,"instance-added")==2&&
          kinds(constraint,"instance-removed")==2&&kinds(constraint,"call-binding")==3);
    check(constraint.at("changes").size()==8);
    const Json layout_report=read("layout");
    compare_reports(layout_report,layout_report,"no-observed-change");
    check(compare_reports(read("unused"),base,"unknown-observation").at("unknown").at(0)=="unavailable-or-derived-layout");
    for(const auto* tag:{"fields129","depth","bytes","nodes","rows"}) {
        const auto limited=read(tag);
        check(compare_reports(limited,base,"observation-budget").at("truncated")==true);
        check(compare_reports(base,limited,"observation-budget").at("side")=="previous");
    }
    Json previous=base;
    previous["cxxEdition"]=23u;
    compare_reports(base,previous,"incompatible-context");
    previous.erase("declarationObservations");
    compare_reports(base,previous,"unsupported-observation");
    previous=base;
    previous["declarationObservations"]["reusable"]=true;
    compare_reports(previous,base,"unsupported-observation");
    rejects(base);
    std::cout<<"ordinary declaration impact checks passed\n";
    return 0;
}
