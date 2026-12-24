#include "editor_document_highlights.hpp"
#include "editor_current.hpp"
#include <map>
namespace cx::editor {
std::vector<HighlightOccurrence> current_symbol_occurrences(Session& session) {
    std::vector<HighlightOccurrence> output;
    if(!session.provider_facts.is_object()||!session.provider_facts.contains("documents")||
       !session.provider_facts["documents"].is_object())return output;
    for(auto it=session.provider_facts["documents"].begin();it!=session.provider_facts["documents"].end();++it){
        const auto* facts=current_editor_provider_document(session,it.key());
        if(!facts||!facts->contains("version")||!facts->at("version").is_number_integer())continue;
        const auto& symbols=facts->value("symbols",Json::array());
        if(!symbols.is_array())continue;
        for(const auto& record:symbols){
            if(!record.is_object()||!record.contains("identity")||!record["identity"].is_object())continue;
            const auto& identity=record["identity"];
            SymbolIdentity symbol{identity.value("provider",string{}),identity.value("id",string{})};
            if(symbol.provider.empty()||symbol.id.empty())continue;
            auto add=[&](const Json& location){
                if(!location.is_object()||!location.contains("uri")||!location["uri"].is_string()||
                   !location.contains("range"))return;
                try {
                    const auto mapped=cxlsp_location(session,location);
                    if(!mapped)return;
                    const auto uri=document_uri_key(mapped->at("uri").get<string>());
                    const auto* document=editor_document(session.documents,uri);
                    if(!document)return;
                    auto version=location.value("version",facts->at("version"));
                    if(document_uri_key(location["uri"].get<string>())!=uri){
                        const auto* source=current_editor_provider_document(session,uri);
                        if(!source)return;
                        version=source->at("version");
                    }
                    if(!version.is_number_integer()||version!=document->at("version"))return;
                    const auto& text=document->at("text").get_ref<const string&>();
                    const auto& bounds=mapped->at("range");
                    if(position_offset(text,bounds.at("start"))>=position_offset(text,bounds.at("end")))return;
                    const auto access=location.value("access",string{});
                    const int kind=access=="write"?3:access=="read"?2:1;
                    output.push_back({{symbol,uri,bounds,version.get<std::int64_t>()},kind});
                }catch(const std::exception&){}
            };
            if(record.contains("range")){
                add({{"uri",it.key()},{"range",record.value("selectionRange",record["range"])},
                     {"version",facts->at("version")},{"access",record.value("access",string{})}});
            }
            for(const char* field:{"references","definition","declaration"}){
                if(!record.contains(field))continue;
                const auto& locations=record[field];
                if(locations.is_array())for(const auto& location:locations)add(location);
                else if(locations.is_object())add(locations);
            }
        }
    }
    return output;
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
