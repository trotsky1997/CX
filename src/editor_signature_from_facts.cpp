#include "editor_signature_from_facts.hpp"
#include "editor_call_signature_overloads.hpp"
#include <algorithm>
#include <set>
namespace cx::editor {
Json signature_from_facts(const Json& native_document,const string& text,
                          std::size_t callee_offset,const string& name,
                          std::size_t active_parameter) {
    if(!native_document.is_object()||!native_document.contains("types")||
       !native_document["types"].is_array())return nullptr;
    Json signatures=Json::array();std::set<string> seen;
    for(const auto& row:native_document["types"]){
        if(!row.is_object()||!row.contains("range"))continue;
        const auto& range=row["range"];
        std::size_t begin,end;
        try {begin=position_offset(text,range.at("start"));end=position_offset(text,range.at("end"));}
        catch(const std::exception&){continue;}
        if(begin==end ? callee_offset!=begin : callee_offset<begin||callee_offset>=end)continue;
        if (row.contains("cx") && row["cx"].is_object() && row["cx"].contains("callContext")) {
            const auto& call = row["cx"]["callContext"];
            if (call.is_object() && call.value("arityKnown", false) && call.contains("parameters") &&
                call["parameters"].is_array() && call.contains("returnType") && call["returnType"].is_object()) {
                const auto& returned = call["returnType"];
                const auto result = returned.value("cppSpelling", returned.value("spelling", string{}));
                Json parameters = Json::array();
                string label = result + " " + name + "(";
                bool complete = !result.empty();
                for (const auto& parameter : call["parameters"]) {
                    if (!parameter.is_object() || !parameter.contains("type") || !parameter["type"].is_object()) {
                        complete = false; break;
                    }
                    const auto& type = parameter["type"];
                    string spelling = type.value("cppSpelling", type.value("spelling", string{}));
                    if (spelling.empty()) { complete = false; break; }
                    const auto parameter_name = parameter.value("name", string{});
                    if (!parameter_name.empty()) spelling += " " + parameter_name;
                    if (!parameters.empty()) label += ", ";
                    label += spelling; parameters.push_back({{"label", spelling}});
                }
                if (complete) {
                    if (call.value("variadic", false)) {
                        if (!parameters.empty()) label += ", ";
                        label += "..."; parameters.push_back({{"label", "..."}});
                    }
                    label += ")";
                    if (seen.insert(label).second) signatures.push_back({{"label", label}, {"parameters", std::move(parameters)},
                        {"documentation", "CXC selected direct call"}});
                }
            }
        }
        for(const char* field:{"declared","computed"}){
            if(!row.contains(field)||!row[field].is_object())continue;
            const auto& type=row[field];
            if(type.value("provider",string{})!="cxc")continue;
            const bool function=type.value("typeKindName",string{})=="function"||
                type.value("typeKind",Json{})==10;
            if(function){auto overloads=signature_from_overloads(native_document,text,callee_offset,name,active_parameter,type);if(!overloads.is_null())return overloads;}
            if(!function||!type.contains("parameterSpellings")||!type["parameterSpellings"].is_array())continue;
            auto result=type.value("elementSpelling",Json{});
            if(!result.is_string())continue;
            string label=result.get<string>()+" "+name+"(";
            Json parameters=Json::array();bool complete=true;
            for(const auto& arg:type["parameterSpellings"]){
                if(!arg.is_string()||arg.get_ref<const string&>().empty()){complete=false;break;}
                if(!parameters.empty())label+=", ";
                const auto spelling=arg.get<string>();
                label+=spelling;parameters.push_back({{"label",spelling}});
            }
            if(!complete)continue;
            if(type.value("variadic",false)){
                if(!parameters.empty())label+=", ";
                label+="...";parameters.push_back({{"label","..."}});
            }
            label+=")";
            if(seen.insert(label).second)signatures.push_back({{"label",label},{"parameters",std::move(parameters)},
                {"documentation","CXC compiler function type"}});
        }
    }
    if(signatures.empty())return nullptr;
    Json response={{"signatures",signatures},{"activeSignature",0}};
    const auto count=signatures[0]["parameters"].size();
    if(count)response["activeParameter"]=std::min(active_parameter,count-1);
    return response;
}
}
