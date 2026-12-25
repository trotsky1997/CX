#include "editor_document_highlights.hpp"
#include "editor_current.hpp"
#include <map>
#include <algorithm>
#include <set>
namespace cx::editor {
std::vector<HighlightOccurrence> current_symbol_occurrences(Session& session, std::vector<SymbolIdentity>* unavailable) {
    std::vector<HighlightOccurrence> output;
    if(!session.provider_facts.is_object()||!session.provider_facts.contains("documents")||
       !session.provider_facts["documents"].is_object())return output;
    for(auto it=session.provider_facts["documents"].begin();it!=session.provider_facts["documents"].end();++it){
        const auto* facts=current_editor_provider_document(session,it.key());
        if(!facts||!facts->contains("version")||!facts->at("version").is_number_integer())continue;
        const auto& symbols=facts->value("symbols",Json::array());
        if(!symbols.is_array())continue;
        // Provider symbol trees carry actual child identities even when the
        // containing namespace/class has no semantic identity of its own.
        std::vector<const Json*> pending;
        for(auto row=symbols.rbegin();row!=symbols.rend();++row)pending.push_back(&*row);
        while(!pending.empty()){
            const auto& record=*pending.back();pending.pop_back();
            // A normalized symbol row can explicitly bind its declaration
            // (and nested path) to a document generation. Respect that binding.
            if(!record.is_object())continue;
            if(record.contains("uri")&&(!record.at("uri").is_string()||
               document_uri_key(record.at("uri").get<string>())!=document_uri_key(it.key())))continue;
            if(record.contains("version")&&(!record.at("version").is_number_integer()||
               record.at("version")!=facts->at("version")))continue;
            if(record.contains("children")&&record.at("children").is_array()){
                const auto& children=record.at("children");
                for(auto child=children.rbegin();child!=children.rend();++child)pending.push_back(&*child);
            }
            if(!record.contains("identity")||!record["identity"].is_object())continue;
            const auto& identity=record["identity"];
            if(!identity.contains("provider")||!identity["provider"].is_string()||
               !identity.contains("id")||!identity["id"].is_string())continue;
            SymbolIdentity symbol{identity["provider"].get<string>(),identity["id"].get<string>()};
            if(symbol.provider.empty()||symbol.id.empty())continue;
            auto note_unavailable=[&]{
                if(unavailable && std::find(unavailable->begin(),unavailable->end(),symbol)==unavailable->end())
                    unavailable->push_back(symbol);
            };
            auto add=[&](const Json& location){
                if(!location.is_object()||!location.contains("uri")||!location["uri"].is_string()||
                   !location.contains("range")){note_unavailable();return;}
                try {
                    const auto mapped=cxlsp_location(session,location);
                    if(!mapped){note_unavailable();return;}
                    const auto uri=document_uri_key(mapped->at("uri").get<string>());
                    const auto* document=editor_document(session.documents,uri);
                    if(!document){note_unavailable();return;}
                    auto version=location.value("version",facts->at("version"));
                    if(document_uri_key(location["uri"].get<string>())!=uri){
                        const auto* source=current_editor_provider_document(session,uri);
                        if(!source){note_unavailable();return;}
                        version=source->at("version");
                    }
                    if(!version.is_number_integer()||version!=document->at("version")){note_unavailable();return;}
                    const auto& text=document->at("text").get_ref<const string&>();
                    const auto& bounds=mapped->at("range");
                    if(position_offset(text,bounds.at("start"))>=position_offset(text,bounds.at("end"))){note_unavailable();return;}
                    const auto access=location.value("access",string{});
                    const int kind=access=="write"?3:access=="read"?2:1;
                    output.push_back({{symbol,uri,bounds,version.get<std::int64_t>()},kind});
                }catch(const std::exception&){note_unavailable();}
            };
            if(record.contains("range")){
                add({{"uri",it.key()},{"range",record.value("selectionRange",record["range"])},
                     {"version",facts->at("version")},{"access",record.contains("access")?record.at("access"):Json("")}});
            }
            for(const char* field:{"references","definition","declaration"}){
                if(!record.contains(field))continue;
                const auto& locations=record[field];
                if(locations.is_array())for(const auto& location:locations)add(location);
                else if(locations.is_object())add(locations);
                else note_unavailable();
            }
        }
    }
    return output;
}
namespace {
std::optional<Json> native_report_document_navigation(const Session& session, const string& uri,
    const Json& position, bool declarations_only) {
    if (session.provider_facts.value("provider", string{}) != "cxc" ||
        !session.provider_facts.contains("snapshot") ||
        !session.provider_facts.at("snapshot").is_number_integer() ||
        session.provider_facts.at("snapshot") != session.snapshot) return std::nullopt;
    const auto* doc = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    if (!doc || !facts || !doc->at("version").is_number_integer() ||
        !facts->contains("version") || !facts->at("version").is_number_integer() ||
        !facts->contains("sourceText") || facts->at("sourceText") != doc->at("text") ||
        !facts->contains("types") || !facts->at("types").is_array() ||
        (facts->contains("symbols") && (!facts->at("symbols").is_array() || !facts->at("symbols").empty())))
        return std::nullopt;
    const auto& text = doc->at("text").get_ref<const string&>();
    const auto version = doc->at("version").get<std::int64_t>();
    const auto requested = position_offset(text, position);
    using Bounds = std::pair<std::size_t, std::size_t>;
    struct Row { SymbolIdentity id; Json range; bool declaration; };
    std::map<Bounds, Row> rows;
    std::set<Bounds> ambiguous;
    std::map<string, string> names;
    std::set<string> conflicting_ids;
    for (const auto& type : facts->at("types")) {
        if (!type.is_object() || !type.contains("range") || !type.contains("cx") ||
            !type.at("cx").is_object()) continue;
        const auto& meta = type.at("cx");
        if (meta.value("provider", string{}) != "cxc" || meta.value("origin", string{}) != "cxc.editor-facts.v1" ||
            meta.value("rangeMeaning", string{}) != "compiler-identifier-byte-range" ||
            !meta.contains("physicalRange") || !meta.at("physicalRange").is_object() ||
            !meta.contains("entity") || !meta.at("entity").is_object()) continue;
        const auto& entity = meta.at("entity");
        if (entity.value("identityScope", string{}) != "report" ||
            !entity.contains("reportUnit") || !entity.at("reportUnit").is_string() ||
            entity.at("reportUnit").get_ref<const string&>().empty() ||
            !entity.contains("reportEntityId") || !entity.at("reportEntityId").is_number_integer() ||
            entity.at("reportEntityId") <= 0 ||
            !entity.contains("name") || !entity.at("name").is_string() ||
            entity.at("name").get_ref<const string&>().empty()) continue;
        const auto& physical = meta.at("physicalRange");
        try {
            if (!physical.contains("file") || !physical.at("file").is_string()) continue;
            const auto observed_file = path(physical.at("file").get_ref<const string&>());
            if (!observed_file.is_absolute() ||
                document_uri_key(document_file_uri(observed_file.lexically_normal())) != document_uri_key(uri)) continue;
            const auto& range = type.at("range");
            const auto begin = position_offset(text, range.at("start"));
            const auto end = position_offset(text, range.at("end"));
            if (begin >= end || !physical.contains("beginByte") || !physical.at("beginByte").is_number_integer() ||
                !physical.contains("endByte") || !physical.at("endByte").is_number_integer() ||
                physical.at("beginByte") != begin || physical.at("endByte") != end ||
                text.substr(begin, end - begin) != entity.at("name").get_ref<const string&>()) continue;
            const auto mapped = cxlsp_location(session, {{"uri", uri}, {"range", range}});
            if (!mapped || document_uri_key(mapped->at("uri").get<string>()) != document_uri_key(uri) ||
                mapped->at("range") != range) continue;
            // This identity exists only inside this read-only document query.
            const auto id = Json::array({entity.at("reportUnit"), entity.at("reportEntityId")}).dump();
            const auto name = entity.at("name").get<string>();
            const auto [entry, new_name] = names.emplace(id, name);
            if (!new_name && entry->second != name) conflicting_ids.insert(id);
            SymbolIdentity scoped{"cxc-report-local-highlight", id};
            const Bounds bounds{begin, end};
            const bool declaration = meta.value("observationKind", Json{}) == "declaration";
            const auto [previous, inserted] = rows.emplace(bounds, Row{scoped, range, declaration});
            if (!inserted) {
                if (previous->second.id != scoped) ambiguous.insert(bounds);
                else previous->second.declaration = previous->second.declaration || declaration;
            }
        } catch (const std::exception&) {}
    }
    // An ambiguous selected range cannot establish an identity. Other
    // observed unambiguous ranges of a selected identity remain displayable.
    for (const auto& bounds : ambiguous)
        if (requested >= bounds.first && requested < bounds.second) return Json::array();
    if (declarations_only) {
        std::optional<SymbolIdentity> selected;
        for (const auto& [bounds, row] : rows) {
            if (requested < bounds.first || requested >= bounds.second) continue;
            if (conflicting_ids.contains(row.id.id) || (selected && *selected != row.id))
                return Json::array();
            selected = row.id;
        }
        if (!selected) return std::nullopt;
        Json declarations = Json::array();
        for (const auto& [bounds, row] : rows)
            if (row.id == *selected && row.declaration && !ambiguous.contains(bounds) &&
                !conflicting_ids.contains(row.id.id))
                declarations.push_back({{"uri", uri}, {"range", row.range}});
        return declarations;
    }
    std::vector<HighlightOccurrence> observed;
    for (const auto& [bounds, row] : rows)
        if (!ambiguous.contains(bounds) && !conflicting_ids.contains(row.id.id))
            observed.push_back({{row.id, uri, row.range, version}, 1});
    return document_highlights(uri, text, version, position, observed);
}
}
Json native_report_document_highlights(const Session& session, const string& uri,
    const Json& position) {
    return native_report_document_navigation(session, uri, position, false).value_or(Json::array());
}
std::optional<Json> native_report_document_declarations(const Session& session, const string& uri,
    const Json& position) {
    return native_report_document_navigation(session, uri, position, true);
}

Json document_highlights(const string& uri,const string& text,std::int64_t version,
                         const Json& position,const std::vector<HighlightOccurrence>& occurrences) {
    const auto offset=position_offset(text,position);
    const auto key=document_uri_key(uri);
    std::optional<SymbolIdentity> selected;
    using Bounds=std::pair<std::size_t,std::size_t>;
    std::vector<std::pair<Bounds,const HighlightOccurrence*>> current;
    for(const auto& entry:occurrences){
        const auto& item=entry.occurrence;
        // HighlightKind is a closed protocol enum; a malformed record
        // cannot establish the selected semantic identity or an output kind.
        if(entry.kind<1||entry.kind>3)continue;
        if(item.expected_version!=version||document_uri_key(item.uri)!=key||
           item.symbol.id.empty()||item.symbol.provider.empty())continue;
        try {
            const auto begin=position_offset(text,item.range.at("start"));
            const auto end=position_offset(text,item.range.at("end"));
            if(begin>=end)continue;
            current.push_back({{begin,end},&entry});
            if(offset>=begin&&offset<end){
                if(selected&&*selected!=item.symbol)return Json::array();
                selected=item.symbol;
            }
        }catch(const std::exception&){}
    }
    Json result=Json::array();
    if(!selected)return result;
    std::map<Bounds,Json> unique;
    for(const auto& [bounds,entry]:current){
        if(entry->occurrence.symbol!=*selected)continue;
        auto [it,fresh]=unique.emplace(bounds,Json{{"range",entry->occurrence.range},{"kind",entry->kind}});
        if(!fresh&&it->second["kind"]!=entry->kind){
            const int old=it->second["kind"].get<int>();
            it->second["kind"]=old==1?entry->kind:entry->kind==1?old:3;
        }
    }
    for(const auto& [bounds,item]:unique)result.push_back(item);
    return result;
}
}
