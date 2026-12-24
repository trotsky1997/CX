// SPDX-License-Identifier: Apache-2.0
#include "cps_conditional_usage.hpp"
#include <set>

namespace cx::cps {
namespace {
Result<bool> selector(const Json& value,const string& actual) {
    bool matched=false;
    const auto item=[&](const Json& selected)->Result<bool> {
        if(!selected.is_string() || selected.get_ref<const string&>().empty())
            return std::unexpected(Error{"cps-conditional","Condition values must be nonempty strings",{}});
        return selected=="*" || selected==actual;
    };
    if(!value.is_array()) return item(value);
    if(value.empty() || value.size()>256)
        return std::unexpected(Error{"cps-conditional","Condition selector array must contain 1 to 256 values",{}});
    for(const auto& selected:value) {
        auto result=item(selected); if(!result) return result;
        matched=matched || *result;
    }
    return matched;
}
void strings(const Json& value) {
    if(!value.is_array()) throw std::invalid_argument("Usage list must be an array");
    for(const auto& item:value) if(!item.is_string()) throw std::invalid_argument("Usage list entries must be strings");
}
void append(Json& destination,const Json& addition) {
    strings(addition);
    if(destination.is_null()) destination=Json::array();
    strings(destination);
    for(const auto& value:addition) destination.push_back(value);
}
void language_lists(Json& destination,const Json& addition) {
    if(!addition.is_object() && !destination.is_object()) { append(destination,addition); return; }
    if(destination.is_array()) destination=Json{{"*",destination}};
    if(destination.is_null()) destination=Json::object();
    if(!destination.is_object()) throw std::invalid_argument("Language usage must be a list or language map");
    if(addition.is_array()) append(destination["*"],addition);
    else {
        if(!addition.is_object()) throw std::invalid_argument("Language usage must be a list or language map");
        for(const auto& [language,values]:addition.items()) {
            if(language.empty()) throw std::invalid_argument("Language usage needs a nonempty language");
            append(destination[language],values);
        }
    }
}
void merge(Json& destination,const Json& usage) {
    if(!usage.is_object()) throw std::invalid_argument("Conditional usage must be an object");
    static const std::set<string> lists{"compile_features","link_flags","link_features","link_libraries","link_languages",
        "requires","compile_requires","link_requires","dyld_requires"};
    for(const auto& [field,value]:usage.items()) {
        if(field=="includes" || field=="embeds" || field=="compile_flags")
            language_lists(destination[field],value);
        else if(lists.contains(field)) append(destination[field],value);
        else if(field=="definitions") {
            if(!value.is_object()) throw std::invalid_argument("Definitions must be a language map");
            if(destination[field].is_null()) destination[field]=Json::object();
            if(!destination[field].is_object()) throw std::invalid_argument("Base definitions must be a language map");
            for(const auto& [language,definitions]:value.items()) {
                if(language.empty() || !definitions.is_object()) throw std::invalid_argument("Definitions need language/name maps");
                auto& selected=destination[field][language];
                if(selected.is_null()) selected=Json::object();
                if(!selected.is_object()) throw std::invalid_argument("Base definitions need a name map");
                for(const auto& [name,replacement]:definitions.items()) {
                    if(name.empty() || (!replacement.is_null() && !replacement.is_string()))
                        throw std::invalid_argument("Definition requires a name and optional string value");
                    selected[name]=replacement;
                }
            }
        } else if(field=="file_sets") {
            if(!value.is_array()) throw std::invalid_argument("Conditional file_sets must be an array");
            if(destination[field].is_null()) destination[field]=Json::array();
            if(!destination[field].is_array()) throw std::invalid_argument("Base file_sets must be an array");
            for(const auto& set:value) {
                if(!set.is_object()) throw std::invalid_argument("File set must be an object");
                destination[field].push_back(set);
            }
        } else if(field=="cpp_module_metadata") {
            if(!value.is_string() && !value.is_object()) throw std::invalid_argument("Module metadata must be a path or explicit request");
            destination[field]=value;
        } else throw std::invalid_argument("Unsupported conditional usage field: "+field);
    }
}
}
Result<SelectedComponent> conditional_usage(const Package& package,const SelectedComponent& component,
                                             const ResolveOptions& options) {
    const auto extension=component.attributes.find("x_cx_conditional_usage");
    if(extension==component.attributes.end()) return component;
    try {
        if(!extension->is_array() || extension->size()>256)
            throw std::invalid_argument("x_cx_conditional_usage must be an array of at most 256 rules");
        auto result=component;
        result.attributes.erase("x_cx_conditional_usage");
        Json matched=Json::array();
        for(std::size_t index=0;index<extension->size();++index) {
            const auto& rule=extension->at(index);
            if(!rule.is_object() || !rule.contains("when") || !rule.at("when").is_object() ||
               !rule.contains("usage") || rule.size()!=2)
                throw std::invalid_argument("Conditional rule requires exactly when and usage objects");
            Json prepared=Json::object(); merge(prepared,rule.at("usage"));
            bool match=true;
            for(const auto& [key,value]:rule.at("when").items()) {
                if(key=="configuration" || key=="language") {
                    auto selected=selector(value,key=="configuration"?component.configuration:options.language);
                    if(!selected) return std::unexpected(Error{selected.error().code,selected.error().message,package.descriptor});
                    match=match && *selected;
                } else if(key=="platform") {
                    auto supported=platform_matches(value,value);
                    if(!supported) return std::unexpected(Error{supported.error().code,supported.error().message,package.descriptor});
                } else throw std::invalid_argument("Unsupported condition selector: "+key);
            }
            if(match && rule.at("when").contains("platform")) {
                auto selected=platform_matches(rule.at("when").at("platform"),options.target);
                if(!selected) return std::unexpected(Error{selected.error().code,selected.error().message,package.descriptor});
                match=*selected;
            }
            if(match) { merge(result.attributes,rule.at("usage")); matched.push_back(index); }
        }
        result.attributes["x_cx_conditional_matches"]=std::move(matched);
        return result;
    } catch(const std::exception& error) {
        return std::unexpected(Error{"cps-conditional",error.what(),package.descriptor});
    }
}
}
