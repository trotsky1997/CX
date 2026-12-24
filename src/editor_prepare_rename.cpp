// SPDX-License-Identifier: Apache-2.0
#include "editor_prepare_rename.hpp"
#include "editor_current.hpp"
#include "editor_document_highlights.hpp"
#include <algorithm>
#include <optional>
#include <set>
#include <utility>

namespace cx::editor {
namespace {

bool identifier(const string& name) {
    auto start = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (name.empty() || !start(static_cast<unsigned char>(name.front()))) return false;
    static const std::set<string> reserved{
        "alignas","alignof","and","and_eq","asm","auto","bitand","bitor",
        "bool","break","case","catch","char","char8_t","char16_t","char32_t",
        "class","compl","concept","const","consteval","constexpr","constinit",
        "const_cast","continue","co_await","co_return","co_yield","decltype",
        "default","delete","do","double","dynamic_cast","else","enum","explicit",
        "export","extern","false","float","for","friend","goto","if","import",
        "inline","int","long","module","mutable","namespace","new","noexcept",
        "not","not_eq","nullptr","operator","or","or_eq","private","protected",
        "public","register","reinterpret_cast","requires","return","short","signed",
        "sizeof","static","static_assert","static_cast","struct","switch","template",
        "this","thread_local","throw","true","try","typedef","typeid","typename",
        "union","unsigned","using","virtual","void","volatile","wchar_t","while",
        "xor","xor_eq"
    };
    return !reserved.contains(name) && std::all_of(name.begin() + 1, name.end(),
        [&](unsigned char c) { return start(c) || (c >= '0' && c <= '9'); });
}

bool complete(const SymbolIdentity& symbol) {
    return !symbol.provider.empty() && !symbol.id.empty();
}

std::optional<SymbolIdentity> symbol_identity(const Json& symbol) {
    if (!symbol.is_object() || !symbol.contains("identity")) return std::nullopt;
    const auto& identity = symbol.at("identity");
    if (!identity.is_object() || !identity.contains("provider") ||
        !identity.at("provider").is_string() || !identity.contains("id") ||
        !identity.at("id").is_string()) return std::nullopt;
    SymbolIdentity result{identity.at("provider").get<string>(), identity.at("id").get<string>()};
    if (!complete(result)) return std::nullopt;
    return result;
}

} // namespace

Json prepare_rename_at(const string& uri, const string& text,
                       std::int64_t version, const Json& position,
                       const std::vector<SymbolOccurrence>& occurrences) {
    if (uri.empty() || version < 0) return nullptr;
    const auto offset = position_offset(text, position);
    std::optional<SymbolIdentity> selected;
    std::optional<std::pair<std::size_t, std::size_t>> bounds;
    Json selected_range;
    for (const auto& occurrence : occurrences) {
        if (occurrence.expected_version != version || occurrence.uri.empty() ||
            document_uri_key(occurrence.uri) != document_uri_key(uri)) continue;
        try {
            const auto begin = position_offset(text, occurrence.range.at("start"));
            const auto end = position_offset(text, occurrence.range.at("end"));
            if (begin >= end || offset < begin || offset >= end) continue;
            // An unidentified overlapping observation cannot authorize a rename.
            if (!complete(occurrence.symbol) || !identifier(text.substr(begin, end - begin)))
                return nullptr;
            if (selected && (!(*selected == occurrence.symbol) ||
                *bounds != std::make_pair(begin, end))) return nullptr;
            selected = occurrence.symbol;
            bounds = std::make_pair(begin, end);
            selected_range = occurrence.range;
        } catch (const RpcFault&) {
            throw;
        } catch (const std::exception&) {
            // A malformed fact cannot identify a source token.
        }
    }
    if (!selected || !bounds) return nullptr;
    return {{"range", selected_range},
            {"placeholder", text.substr(bounds->first, bounds->second - bounds->first)}};
}

Json typed_prepare_rename(Session& session, const Json& params) {
    string uri;
    const auto& document=current_editor_document(session,params,uri);
    if(!params.contains("position"))throw RpcFault(-32602,"Rename requires a position");
    const auto& text=document.at("text").get_ref<const string&>();
    std::vector<SymbolOccurrence> occurrences;
    for(auto& entry:current_symbol_occurrences(session))occurrences.push_back(std::move(entry.occurrence));
    return prepare_rename_at(uri,text,document.at("version").get<std::int64_t>(),params.at("position"),occurrences);
}
} // namespace cx::editor
