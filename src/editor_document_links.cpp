// SPDX-License-Identifier: Apache-2.0
#include "editor_document_links.hpp"
#include "editor_current.hpp"
#include "editor_include_graph.hpp"
#include <algorithm>
#include <cctype>
#include <set>
#include <limits>

namespace cx::editor {
namespace {
constexpr auto provider = "cxlsp-explicit-link";
bool natural(const Json& value) {
    return value.is_number_integer() && (value.is_number_unsigned() || value.get<std::int64_t>() >= 0);
}
bool exact_version(const Json& a, const Json& b) {
    const auto representable = [](const Json& value) {
        return value.is_number_integer() && (!value.is_number_unsigned() ||
            value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    };
    return representable(a) && representable(b) && a.get<std::int64_t>() == b.get<std::int64_t>();
}
bool exact_snapshot(const Json& value, std::uint64_t snapshot) {
    return natural(value) && value.get<std::uint64_t>() == snapshot;
}
const Json* bound_link_facts(const Session& session, const string& uri, const Json& document) {
    if (!session.provider_facts.is_object() || !session.provider_facts.contains("snapshot") ||
        !exact_snapshot(session.provider_facts.at("snapshot"), session.snapshot)) return nullptr;
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != document.at("text") ||
        !facts->contains("version") || !exact_version(facts->at("version"), document.at("version"))) return nullptr;
    return facts;
}
bool target_uri(const Json& target) {
    if (!target.is_string()) return false;
    const auto& value = target.get_ref<const string&>();
    if (value.empty() || value.size() > 16384 || value.find_first_of("\r\n\0", 0, 3) != string::npos) return false;
    // Explicit provider links are local editor material, not executable URI
    // schemes, embedded data, remote file shares or a network access facility.
    if (!value.starts_with("file:")) return false;
    try {
        const auto file = document_file_path(value);
        const auto spelling = u8(file);
        return file.is_absolute() && !spelling.starts_with("//") && !spelling.starts_with("\\\\");
    } catch (const std::exception&) { return false; }
}
std::optional<Json> mapped_link_range(const Session& session, const Json& document, const string& uri, const Json& range) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return std::nullopt;
    try {
        const auto& text = document.at("text").get_ref<const string&>();
        const auto begin = position_offset(text, range.at("start")), end = position_offset(text, range.at("end"));
        if (begin >= end || offset_position(text, begin) != range.at("start") || offset_position(text, end) != range.at("end")) return std::nullopt;
        const auto mapped = cxlsp_location(session, {{"uri", uri}, {"range", range}});
        if (!mapped || document_uri_key(mapped->at("uri").get<string>()) != document_uri_key(uri)) return std::nullopt;
        const auto& mapped_range = mapped->at("range");
        if (mapped_range.at("start") == mapped_range.at("end")) return std::nullopt;
        return std::optional<Json>(std::in_place, mapped_range);
    } catch (const std::exception&) { return std::nullopt; }
}
Json explicit_link(const Session& session, const Json& document, const string& uri, const Json& fact, std::size_t index) {
    if (!fact.is_object() || !fact.contains("range")) return nullptr;
    const auto range = mapped_link_range(session, document, uri, fact.at("range"));
    if (!range) return nullptr;
    Json item{{"range", *range}, {"data", {{"provider", provider}, {"uri", uri}, {"version", document.at("version")},
        {"snapshot", session.snapshot}, {"index", index}}}};
    if (fact.contains("target") && target_uri(fact.at("target"))) item["target"] = fact.at("target");
    if (fact.contains("tooltip") && fact.at("tooltip").is_string()) item["tooltip"] = fact.at("tooltip");
    return item;
}
}
Json native_document_links(Session& session, const Json& params, std::size_t limit) {
    string uri; const auto& document = current_editor_document(session, params, uri);
    if (params.at("textDocument").contains("version") &&
        !exact_version(params.at("textDocument").at("version"), document.at("version")))
        throw RpcFault(-32802, "Document link request version is stale");
    Json result = Json::array();
    std::set<string> ranges, explicit_items;
    const auto* facts = bound_link_facts(session, uri, document);
    if (facts && facts->contains("links") && facts->at("links").is_array()) {
        for (std::size_t index = 0; index < facts->at("links").size() && result.size() < limit; ++index) {
            auto item = explicit_link(session, document, uri, facts->at("links")[index], index);
            if (item.is_null()) continue;
            const auto& fact = facts->at("links")[index];
            const auto target = item.contains("target") ? Json(document_uri_key(item.at("target").get<string>())) : fact.value("target", Json{});
            const auto key = item.at("range").dump() + ":" + target.dump() + ":" + fact.value("targetKey", Json{}).dump();
            ranges.insert(item.at("range").dump());
            if (explicit_items.insert(key).second) result.push_back(std::move(item));
        }
    }
    // Retain ordinary source include/import links, explicitly marked as open
    // document candidates. They do not grant compiler/preprocessor certainty.
    for (auto item : include_document_links(session, params)) {
        if (result.size() >= limit) break;
        if (ranges.insert(item.at("range").dump()).second) {
            item["data"]["uri"] = uri; item["data"]["version"] = document.at("version");
            result.push_back(std::move(item));
        }
    }
    return result;
}
Json resolve_document_link(Session& session, const Json& link) {
    if (!link.is_object() || !link.contains("data") || !link.at("data").is_object()) throw RpcFault(-32602, "Document link has no resolution data");
    const auto& data = link.at("data");
    if (data.value("provider", string{}) == "cxlsp-source") {
        if (!data.contains("snapshot") || !exact_snapshot(data.at("snapshot"), session.snapshot) || !data.contains("uri") || !data.at("uri").is_string() || !data.contains("version"))
            throw RpcFault(-32802, "Source document link snapshot is stale");
        const auto uri = document_uri_key(data.at("uri").get<string>());
        const auto* document = editor_document(session.documents, uri);
        if (!document || !exact_version(document->at("version"), data.at("version"))) throw RpcFault(-32802, "Source document link binding is stale");
        for (auto actual : include_document_links(session, {{"textDocument", {{"uri", uri}}}}))
            if (link.contains("range") && actual.at("range") == link.at("range")) {
                actual["data"]["uri"] = uri; actual["data"]["version"] = document->at("version");
                return actual;
            }
        throw RpcFault(-32803, "Source document link has no current open-document candidate");
    }
    if (data.value("provider", string{}) != provider || !data.contains("uri") || !data.at("uri").is_string() ||
        !data.contains("version") || !data.contains("snapshot") || !exact_snapshot(data.at("snapshot"), session.snapshot) ||
        !data.contains("index") || !natural(data.at("index"))) throw RpcFault(-32802, "Document link resolution data is missing or stale");
    const auto uri = document_uri_key(data.at("uri").get<string>());
    const auto* document = editor_document(session.documents, uri);
    const auto* facts = document ? bound_link_facts(session, uri, *document) : nullptr;
    if (!document || !facts || !exact_version(document->at("version"), data.at("version")) || !facts->contains("links") || !facts->at("links").is_array())
        throw RpcFault(-32802, "Document link source binding is stale");
    const auto index = data.at("index").get<std::size_t>();
    if (index >= facts->at("links").size()) throw RpcFault(-32802, "Document link identity is unavailable");
    const auto& fact = facts->at("links")[index];
    auto result = explicit_link(session, *document, uri, fact, index);
    if (result.is_null() || !link.contains("range") || link.at("range") != result.at("range")) throw RpcFault(-32802, "Document link range is stale");
    if (!result.contains("target") && fact.contains("targetKey") && fact.at("targetKey").is_string() &&
        facts->contains("linkTargets") && facts->at("linkTargets").is_object()) {
        const auto key = fact.at("targetKey").get<string>();
        const auto found = facts->at("linkTargets").find(key);
        if (found != facts->at("linkTargets").end() && target_uri(*found)) result["target"] = *found;
    }
    if (!result.contains("target")) throw RpcFault(-32803, "Document link target is absent from explicit current provider facts");
    return result;
}
}
