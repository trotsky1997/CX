// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_rename.hpp"
#include "editor_prepare_rename.hpp"
#include "editor_document_highlights.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace cx::editor {
namespace {
bool identifier(const string& name) {
    if (name.empty()) return false;
    auto start = [](unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
    auto part = [&](unsigned char c) { return start(c) || (c >= '0' && c <= '9'); };
    static const std::set<string> alternative_keywords{"and","and_eq","bitand","bitor","char8_t","char16_t","char32_t","compl","const_cast","dynamic_cast","not","not_eq","or","or_eq","reinterpret_cast","static_cast","typeid","wchar_t","xor","xor_eq"};
    if (alternative_keywords.contains(name)) return false;
    static const std::set<string> reserved{"alignas","alignof","asm","auto","bool","break","case","catch","char","class","concept","const","consteval","constexpr","constinit","continue","co_await","co_return","co_yield","decltype","default","delete","do","double","else","enum","explicit","export","extern","false","float","for","friend","goto","if","import","inline","int","long","module","mutable","namespace","new","noexcept","nullptr","operator","private","protected","public","register","requires","return","short","signed","sizeof","static","static_assert","struct","switch","template","this","thread_local","throw","true","try","typedef","typename","union","unsigned","using","virtual","void","volatile","while"};
    if (reserved.contains(name) || !start(static_cast<unsigned char>(name.front()))) return false;
    return std::all_of(name.begin() + 1, name.end(), [&](unsigned char c) { return part(c); });
}
[[noreturn]] void invalid(const string& message) { throw RpcFault(-32602, message); }
struct Edit { std::size_t begin, end; Json range; };

bool identity_of(const Json& symbol, SymbolIdentity& out) {
    if (!symbol.is_object() || !symbol.contains("identity") || !symbol["identity"].is_object()) return false;
    const auto& identity = symbol["identity"];
    if (!identity.contains("provider") || !identity["provider"].is_string() ||
        !identity.contains("id") || !identity["id"].is_string()) return false;
    out = {identity["provider"].get<string>(), identity["id"].get<string>()};
    return !out.provider.empty() && !out.id.empty();
}
}

Json prepare_symbol_rename(const SymbolIdentity& symbol, const string& replacement,
                           const std::vector<SymbolOccurrence>& occurrences,
                           const Json& documents) {
    if (symbol.provider.empty() || symbol.id.empty()) invalid("Rename requires a complete compiler symbol identity");
    if (!identifier(replacement)) invalid("Replacement must be a valid ASCII identifier");
    if (!documents.is_object()) invalid("Current documents must be an object keyed by URI");
    if (occurrences.empty()) invalid("Rename requires compiler-confirmed declarations or references");

    std::map<string, std::vector<Edit>> grouped;
    std::map<string, std::int64_t> versions;
    std::map<string, string> old_names;
    std::optional<string> old_spelling;
    for (const auto& occurrence : occurrences) {
        if (!(occurrence.symbol == symbol)) invalid("Compiler occurrence has a different symbol identity");
        if (occurrence.uri.empty() || occurrence.expected_version < 0 || !occurrence.range.is_object())
            invalid("Compiler occurrence is incomplete");
        if (!documents.contains(occurrence.uri)) invalid("Compiler occurrence document is not open");
        const auto& doc = documents.at(occurrence.uri);
        if (!doc.is_object() || !doc.contains("text") || !doc["text"].is_string() ||
            !doc.contains("version") || !doc["version"].is_number_integer()) invalid("Current document requires text and integer version");
        const auto version = doc["version"].get<std::int64_t>();
        if (version != occurrence.expected_version) invalid("Compiler occurrence is stale for the current document version");
        try {
            const auto begin = position_offset(doc["text"].get_ref<const string&>(), occurrence.range.at("start"));
            const auto end = position_offset(doc["text"].get_ref<const string&>(), occurrence.range.at("end"));
            if (begin >= end) invalid("Compiler occurrence range must be non-empty and ordered");
            const auto name = doc["text"].get<string>().substr(begin, end - begin);
            if (!identifier(name)) invalid("Compiler occurrence range is not an identifier");
            if (old_spelling && *old_spelling != name) invalid("Compiler symbol occurrences disagree on spelling");
            old_spelling = name;
            auto [it, inserted] = old_names.emplace(occurrence.uri, name);
            if (!inserted && it->second != name) invalid("Compiler occurrences for a symbol disagree on spelling");
            grouped[occurrence.uri].push_back({begin, end, occurrence.range}); versions[occurrence.uri] = version;
        } catch (const RpcFault&) { throw; }
          catch (const std::exception&) { invalid("Compiler occurrence has an invalid LSP range"); }
    }
    Json changes = Json::array();
    for (auto& [uri, edits] : grouped) {
        std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.begin < b.begin || (a.begin == b.begin && a.end < b.end); });
        Json text_edits = Json::array(); std::size_t previous_end = 0; bool first = true;
        for (const auto& edit : edits) {
            if (!first && edit.begin < previous_end) invalid("Compiler occurrence ranges overlap");
            first = false; previous_end = edit.end;
            text_edits.push_back({{"range", edit.range}, {"newText", replacement}});
        }
        changes.push_back({{"textDocument", {{"uri", uri}, {"version", versions.at(uri)}}}, {"edits", text_edits}});
    }
    return {{"documentChanges", changes}};
}

Json typed_symbol_rename(Session& session,const Json& params,bool prepare) {
    string uri;
    const auto& document=current_editor_document(session,params,uri);
    if(!params.contains("position"))invalid("Rename requires a position");
    const auto& text=document.at("text").get_ref<const string&>();
    const auto version=document.at("version").get<std::int64_t>();
    std::vector<SymbolOccurrence> occurrences;
    std::set<string> seen;
    std::vector<SymbolIdentity> unavailable;
    for(auto& entry:current_symbol_occurrences(session,&unavailable)){
        auto& item=entry.occurrence;
        const auto key=item.symbol.provider+"|"+item.symbol.id+"|"+item.uri+"|"+item.range.dump();
        if(seen.insert(key).second)occurrences.push_back(std::move(item));
    }
    const auto prepared=prepare_rename_at(uri,text,version,params.at("position"),occurrences);
    if(prepared.is_null())return nullptr;
    std::optional<SymbolIdentity> identity;
    for(const auto& item:occurrences)
        if(document_uri_key(item.uri)==uri&&item.expected_version==version&&item.range==prepared["range"]){
            if(identity&&*identity!=item.symbol)return nullptr;
            identity=item.symbol;
        }
    if(!identity||std::find(unavailable.begin(),unavailable.end(),*identity)!=unavailable.end())return nullptr;
    std::erase_if(occurrences,[&](const auto& item){return item.symbol!=*identity;});
    if(prepare){
        (void)prepare_symbol_rename(*identity,prepared["placeholder"].get<string>(),occurrences,session.documents);
        return prepared;
    }
    if(!params.contains("newName")||!params["newName"].is_string())invalid("Rename requires newName");
    return prepare_symbol_rename(*identity,params["newName"].get<string>(),occurrences,session.documents);
}
Json typed_document_highlight(Session& session,const Json& params) {
    string uri;
    const auto& document=current_editor_document(session,params,uri);
    if(!params.contains("position"))invalid("Document highlight requires a position");
    const auto occurrences = current_symbol_occurrences(session);
    auto stable = document_highlights(uri,document.at("text").get_ref<const string&>(),
        document.at("version").get<std::int64_t>(),params.at("position"),occurrences);
    if (stable.empty() && std::none_of(occurrences.begin(), occurrences.end(), [&](const auto& entry) {
            return document_uri_key(entry.occurrence.uri) == uri; }))
        return native_report_document_highlights(session, uri, params.at("position"));
    return stable;
}
} // namespace cx::editor
