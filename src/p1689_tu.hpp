// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <expected>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
namespace cx {
struct P1689Tu { std::string module; bool interface=false; std::vector<std::string> imports; };
// CX issues one scan per TU: never infer a provider from a filename or
// assign another rule's output to this unit. Header units need a separate model.
inline std::expected<P1689Tu,std::string> p1689_tu(const nlohmann::json& doc,
                                                   const std::string& output, bool allow_v0){
    using J=nlohmann::json;
    try {
        const auto version=doc.at("version").get<int>();
        if((version!=1&&!(allow_v0&&version==0))||doc.value("revision",0)!=0||
           !doc.at("rules").is_array()||doc["rules"].size()!=1)return std::unexpected("unsupported dependency report");
        const auto& r=doc["rules"][0];
        if(r.at("primary-output")!=output)return std::unexpected("unexpected primary output");
        P1689Tu result;
        auto provided=r.value("provides",J::array()), required=r.value("requires",J::array());
        if(!provided.is_array()||provided.size()>1||!required.is_array())return std::unexpected("invalid module declaration");
        if(!provided.empty()){
            result.module=provided[0].at("logical-name").get<std::string>();
            if(result.module.empty()||provided[0].value("unique-on-source-path",false))return std::unexpected("unsupported module provider");
            result.interface=provided[0].value("is-interface",true);
        }
        for(const auto& item:required){
            if(item.value("lookup-method",std::string("by-name"))!="by-name"||item.value("unique-on-source-path",false))
                return std::unexpected("header units are not supported");
            auto name=item.at("logical-name").get<std::string>();if(name.empty())return std::unexpected("missing module name");
            result.imports.push_back(std::move(name));
        }
        std::sort(result.imports.begin(),result.imports.end());
        result.imports.erase(std::unique(result.imports.begin(),result.imports.end()),result.imports.end());
        return result;
    } catch(const nlohmann::json::exception&){return std::unexpected("invalid dependency report");}
}
inline bool cxc_batch_capability(const nlohmann::json& doc) {
    if(!doc.is_object()||!doc.contains("moduleCompilation")||!doc["moduleCompilation"].is_object())return false;
    const auto& m=doc["moduleCompilation"];
    return m.contains("batchCompile")&&m["batchCompile"]==true&&m.contains("objectLayout")&&
           m["objectLayout"]=="per-unit"&&m.contains("batchOrder")&&m["batchOrder"]=="dependency-first";
}
}
