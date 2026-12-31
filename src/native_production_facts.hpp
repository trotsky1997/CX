// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
inline constexpr std::size_t native_production_facts_limit=32*1024*1024;
inline bool native_production_facts_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
          info.value("typedFactsScope",string{})=="native-typed-facts-v1" &&
          info.value("diagnosticFactsScope",string{})=="native-production-diagnostics-v1";
    }catch(const Json::exception&){return false;}
}
inline std::optional<Json> native_production_json(std::string_view bytes) {
    if(bytes.empty() || bytes.size()>native_production_facts_limit)return {};
    bool duplicate=false;
    std::vector<std::set<string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value) {
        switch(event) {
        case Json::parse_event_t::object_start:members.emplace_back();break;
        case Json::parse_event_t::key:
            if(!members.back().insert(value.get<string>()).second)duplicate=true;
            break;
        case Json::parse_event_t::object_end:members.pop_back();break;
        default:break;
        }
        return true;
    };
    auto report=Json::parse(bytes,callback,false);
    if(duplicate || !report.is_object())return {};
    return report;
}
inline bool native_fact_source(const Json& source,const Path& cwd,const Path& expected) {
    return source.is_string() && !source.get_ref<const string&>().empty() &&
        (cwd/Path(source.get<string>())).lexically_normal()==expected.lexically_normal();
}
inline bool native_fact_text(const Json& v) {return v.is_string() && !v.get_ref<const string&>().empty();}
inline bool native_fact_coordinate(const Json& v) {
    return v.is_number_unsigned() && v.get<std::uint64_t>()>0;
}
inline bool native_fact_point(const Json& p) {
    return native_fact_text(p.at("file")) && native_fact_coordinate(p.at("line")) &&
        native_fact_coordinate(p.at("column"));
}
inline bool native_diagnostic_point(const Json& p) {
    // Mapped Strict diagnostics have an observed source point, but no
    // source-manager system-header classification. Preserve that actual
    // null, rather than rejecting the point or inventing a Boolean.
    return native_fact_point(p) && p.at("columnUnit")=="byte" &&
           (p.at("system").is_boolean() || p.at("system").is_null());
}
// Compact observations deliberately have a different schema and no safety
// or lowering claim. Never accept them in place of a full typed report.
inline std::optional<Json> native_impact_facts(std::string_view bytes,const Path& cwd,
                                               const Path& source,int edition) {
    auto parsed=native_production_json(bytes);
    if(!parsed)return {};
    try {
        const auto& doc=*parsed;
        const auto& work=doc.at("work");
        const auto& facts=doc.at("definitionFacts");
        if(doc.at("schema")!="cxc.native-impact-facts.v1"||doc.at("scope")!="ordinary-tu-v1"||
           doc.at("frontend")!="CXCfronted"||doc.at("accepted")!=true||doc.at("target")!="linux-x64"||
           doc.at("safety")!="ordinary-native"||!native_fact_source(doc.at("source"),cwd,source)||
           !doc.at("cxxEdition").is_number_unsigned()||doc.at("cxxEdition")!=edition||
           !doc.at("entities").is_array()||!work.at("truncated").is_boolean()||
           facts.at("schema")!="cxc.native-definition-facts.v1"||
           facts.at("scope")!="ordinary-scalar-functions-v1"||!facts.at("complete").is_boolean()||
           !facts.at("fallbackReasons").is_array())return {};
        for(const auto* key:{"entityRows","directCalls","dependencies","walkNodes"})
            if(!work.at(key).is_number_unsigned())return {};
        if(work.at("walkNodes")>16384||work.at("entityRows")>256||work.at("directCalls")>512||
           work.at("entityRows")!=doc.at("entities").size())return {};
        for(const auto* key:{"definitions","calls","overloadSets"})
            if(!facts.at(key).is_array() || (!facts.at("complete").get<bool>()&&!facts.at(key).empty()))return {};
        if(facts.at("complete")==true) {
            if(work.at("truncated")!=false || !facts.at("fallbackReasons").empty() ||
               facts.at("calls").size()!=work.at("directCalls") ||
               facts.at("definitions").empty()||facts.at("definitions").size()>doc.at("entities").size())
                return {};
        } else {
            const auto& reasons=facts.at("fallbackReasons");
            if(reasons.size()!=1||!native_fact_text(reasons.at(0))||
               (work.at("truncated")==true&&reasons.at(0)!="observation-budget"))return {};
        }
        return parsed;
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_typed_facts(std::string_view bytes,const Path& cwd,const Path& source,
    int edition,bool strict,const std::map<string,string>& expectedImports) {
    auto parsed=native_production_json(bytes);
    if(!parsed)return {};
    const auto& report=*parsed;
    try {
        if(report.at("schema")!="cxc.native-typed-facts.v1" ||
           report.at("scope")!="native-typed-facts-v1" || report.at("frontend")!="CXCfronted" ||
           report.at("accepted")!=true || report.at("target")!="linux-x64" || report.at("columnUnit")!="byte" ||
           !native_fact_source(report.at("source"),cwd,source) ||
           !report.at("cxxEdition").is_number_unsigned() || report.at("cxxEdition")!=edition ||
           report.at("safety")!=(strict?"strict":"ordinary-native"))return {};
        for(const auto* field:{"dependencies","imports","types","entities","declarations","expressions"})
            if(!report.at(field).is_array())return {};
        for(const auto& dependency:report.at("dependencies"))if(!native_fact_text(dependency))return {};
        std::map<string,string> imports;
        for(const auto& entry:report.at("imports")) {
            if(!native_fact_text(entry.at("name")) || !native_fact_text(entry.at("bmi")) ||
                !imports.emplace(entry.at("name").get<string>(),entry.at("bmi").get<string>()).second)return {};
        }
        if(imports!=expectedImports)return {};
        std::set<std::uint64_t> types,entities;
        for(const auto& row:report.at("types")) {
            if(!native_fact_coordinate(row.at("id")) || !types.insert(row.at("id").get<std::uint64_t>()).second ||
                !native_fact_text(row.at("kind")) || (!row.at("fundamental").is_null() && !native_fact_text(row.at("fundamental"))) ||
                !row.at("cv").is_number_unsigned() || !row.at("parameterTypeIds").is_array())return {};
        }
        for(const auto& row:report.at("entities")) {
            if(!native_fact_coordinate(row.at("id")) || !entities.insert(row.at("id").get<std::uint64_t>()).second ||
                !native_fact_text(row.at("kind")) || (!row.at("name").is_null() && !row.at("name").is_string()) ||
                (!row.at("defined").is_null() && !row.at("defined").is_boolean()) ||
                (!row.at("instantiated").is_null() && !row.at("instantiated").is_boolean()) ||
                !row.at("imported").is_boolean() ||
                (!row.at("module").is_null() && !native_fact_text(row.at("module"))))return {};
        }
        const auto ref=[](const Json& id,const std::set<std::uint64_t>& ids,bool nullable=true) {
            return (nullable&&id.is_null()) || (native_fact_coordinate(id)&&ids.contains(id.get<std::uint64_t>()));
        };
        for(const auto& row:report.at("types")) {
            if(!ref(row.at("elementTypeId"),types))return {};
            for(const auto& id:row.at("parameterTypeIds"))if(!ref(id,types))return {};
        }
        std::uint64_t instances=0,imported=0,calls=0,conversions=0;
        for(const auto& row:report.at("entities")) {
            if(!ref(row.at("typeId"),types) || !ref(row.at("primaryEntityId"),entities))return {};
            if(row.at("instantiated")==true)++instances;
            if(row.at("imported")==true) {
                if(!row.at("module").is_string() || !imports.contains(row.at("module").get<string>()))return {};
                ++imported;
            }
        }
        for(const auto& row:report.at("declarations")) {
            if(!native_fact_point(row) || !ref(row.at("entityId"),entities) || !ref(row.at("typeId"),types))return {};
        }
        for(const auto& row:report.at("expressions")) {
            if(!native_fact_point(row) || !row.at("expressionKind").is_number_unsigned() ||
               (row.at("valueCategory")!="lvalue" && row.at("valueCategory")!="xvalue" && row.at("valueCategory")!="prvalue") ||
               !ref(row.at("typeId"),types) || !ref(row.at("entityId"),entities) ||
               !row.at("directCall").is_boolean())return {};
            if(row.at("directCall")==true)++calls;
            const auto& c=row.at("conversion");
            if(!c.is_null()){
                if(!c.is_object() || !c.at("form").is_number_unsigned() ||
                   !ref(c.at("targetTypeId"),types) || !ref(c.at("resultTypeId"),types))return {};
                ++conversions;
            }
        }
        for(const auto* field:{"functions","blocks","instructions","symbols"})
            if(!report.at("lowering").at(field).is_number_unsigned())return {};
        const auto& w=report.at("work");
        for(const auto* field:{"walkNodes","typeRequests","typeRows","entityRequests","entityRows","declarations",
                               "expressions","conversions","directCalls","templateInstances","importedEntities","dependencies"})
            if(!w.at(field).is_number_unsigned())return {};
        if(w.at("typeRows")!=types.size() || w.at("entityRows")!=entities.size() ||
           w.at("typeRequests")<w.at("typeRows") || w.at("entityRequests")<w.at("entityRows") ||
           w.at("declarations")!=report.at("declarations").size() || w.at("expressions")!=report.at("expressions").size() ||
           w.at("walkNodes")<w.at("expressions") || w.at("dependencies")!=report.at("dependencies").size() ||
           w.at("conversions")!=conversions || w.at("directCalls")!=calls ||
           w.at("templateInstances")!=instances || w.at("importedEntities")!=imported)return {};
        return parsed;
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_diagnostic_facts(std::string_view bytes,const Path& cwd,
    const Path& source,bool success) {
    auto parsed=native_production_json(bytes);
    if(!parsed)return {};
    const auto& report=*parsed;
    try {
        if(report.at("schema")!="cxc.native-diagnostic-facts.v1" ||
           report.at("scope")!="native-production-diagnostics-v1" || report.at("frontend")!="CXCfronted" ||
           report.at("target")!="linux-x64" || !native_fact_source(report.at("source"),cwd,source) ||
           !report.at("accepted").is_boolean() || report.at("accepted")!=success ||
           !report.at("complete").is_boolean() || !report.at("diagnostics").is_array())return {};
        for(const auto* key:{"diagnosticCount","omittedDiagnostics","locationQueries","rangeQueries"})
            if(!report.at(key).is_number_unsigned())return {};
        if(report.at("diagnosticCount")!=report.at("diagnostics").size() ||
           report.at("complete")!=(report.at("omittedDiagnostics")==0) ||
           (success && report.at("complete")!=true) || report.at("rangeQueries")>report.at("locationQueries"))return {};
        bool observedError=false;
        for(const auto& row:report.at("diagnostics")){
            if((row.at("severity")!="error" && row.at("severity")!="warning") ||
               !native_fact_text(row.at("stage")) || !native_fact_text(row.at("message")) ||
               (!row.at("code").is_null() && !native_fact_text(row.at("code"))))return {};
            observedError |= row.at("severity")=="error";
            const auto& point=row.at("location");const auto& range=row.at("range");
            if(!point.is_null() && !native_diagnostic_point(point))return {};
            if(!range.is_null()){
                const auto& start=range.at("start");const auto& end=range.at("end");
                if(point.is_null() || start!=point || !native_diagnostic_point(start) ||
                   !native_diagnostic_point(end) || end.at("file")!=start.at("file") ||
                   end.at("system")!=start.at("system") || range.at("source")!="written-token" ||
                   range.at("endInclusive")!=true || end.at("line")<start.at("line") ||
                   (end.at("line")==start.at("line") && end.at("column")<start.at("column")))return {};
            }
        }
        if((success && observedError) || (!success && !observedError && report.at("complete")==true))return {};
        return parsed;
    }catch(const Json::exception&){return {};}
}
inline Json native_production_diagnostics(const Json& report) {
    Json rows=Json::array();
    for(const auto& actual:report.at("diagnostics")) {
        Json row={{"severity",actual.at("severity")},{"stage",actual.at("stage")},
                  {"message",actual.at("message")},{"origin","CXCfronted"}};
        if(!actual.at("code").is_null())row["code"]=actual.at("code");
        const auto& point=actual.at("location");
        if(!point.is_null()){
            row["source"]=point.at("file");row["line"]=point.at("line");row["column"]=point.at("column");
            row["columnUnit"]=point.at("columnUnit");
        }
        if(!actual.at("range").is_null())row["range"]=actual.at("range");
        rows.push_back(std::move(row));
    }
    return rows;
}
}
