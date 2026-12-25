// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include "editor_cxc_facts.hpp"
#include <limits>
#include <optional>

namespace cx {
namespace {
std::optional<std::size_t> index_value(const Json& value) {
    if (!value.is_number_integer() ||
        (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)) return {};
    const auto number = value.get<std::uint64_t>();
    if (number > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()) ||
        number > (std::numeric_limits<std::size_t>::max)()) return {};
    return static_cast<std::size_t>(number);
}

std::optional<Json> position(const Json& point, const string& encoding,
                             const std::optional<string>& text) {
    if (encoding != "utf16" && encoding != "byte") return {};
    try {
        if (encoding == "byte" && point.is_number_integer() && text) {
            const auto offset = index_value(point);
            if (!offset || *offset > text->size()) return {};
            const auto converted = editor::offset_position(*text, *offset);
            if (editor::position_offset(*text, converted) != *offset) return {};
            return std::optional<Json>{std::in_place, converted};
        }
        if (!point.is_object() || !point.contains("line") || !point.contains("character")) return {};
        const auto line = index_value(point.at("line")), column = index_value(point.at("character"));
        if (!line || !column) return {};
        const Json canonical{{"line", *line}, {"character", *column}};
        if (encoding == "utf16") {
            if (!text) return std::optional<Json>{std::in_place, canonical};
            const auto offset = editor::position_offset(*text, canonical);
            const auto converted = editor::offset_position(*text, offset);
            return converted == canonical ? std::optional<Json>(converted) : std::nullopt;
        }
        if (!text) return {};
        const auto start = editor::position_offset(*text, Json{{"line", *line}, {"character", 0}});
        if (start > text->size()) return {};
        auto end = text->find('\n', start);
        if (end == string::npos) end = text->size();
        if (end > start && (*text)[end - 1] == '\r') --end;
        if (*column > end - start) return {};
        const auto offset = start + *column;
        const auto converted = editor::offset_position(*text, offset);
        if (editor::position_offset(*text, converted) != offset) return {};
        return std::optional<Json>{std::in_place, converted};
    } catch (const std::exception&) {
        return {};
    }
}

bool canonical_range(Json& record, const string& encoding, const std::optional<string>& text) {
    if (!record.contains("range") || !record.at("range").is_object()) return false;
    const auto& range = record.at("range");
    if (!range.contains("start") || !range.contains("end")) return false;
    const auto first = position(range.at("start"), encoding, text);
    const auto last = position(range.at("end"), encoding, text);
    if (!first || !last) return false;
    const auto a = std::pair{first->at("line").get<std::size_t>(), first->at("character").get<std::size_t>()};
    const auto b = std::pair{last->at("line").get<std::size_t>(), last->at("character").get<std::size_t>()};
    if (a > b) return false;
    record["range"] = {{"start", *first}, {"end", *last}};
    record.erase("encoding");
    return true;
}

std::optional<string> document_text(const Json& doc) {
    for (const char* field : {"sourceText", "text"})
        if (doc.contains(field) && doc.at(field).is_string()) return doc.at(field).get<string>();
    return {};
}

void append_record(Json& envelope, Json& doc, Json record, const string& category,
                   const string& uri, const string& default_encoding) {
    auto unsupported = [&](const string& reason) {
        envelope["limitations"].push_back({{"code","unsupported-cxc-observation"},{"message",reason},
                                           {"uri",uri},{"category",category}});
    };
    if (!record.is_object()) { unsupported("Record must be an object."); return; }
    const auto encoding = record.value("encoding", default_encoding);
    if (!canonical_range(record, encoding, document_text(doc))) {
        unsupported("Range requires ordered explicit positions in byte or UTF-16 encoding.");
        return;
    }
    if (category == "types") {
        if (!record.contains("kind")) { unsupported("Type record requires an explicit kind."); return; }
        if (!record.contains("cx")) {
            Json payload = Json::object();
            for (auto field = record.begin(); field != record.end(); ++field)
                if (field.key() != "range" && field.key() != "kind" && field.key() != "uri" && field.key() != "category")
                    payload[field.key()] = field.value();
            record["cx"] = std::move(payload);
        }
    }
    record.erase("uri");
    record.erase("category");
    doc[category].push_back(std::move(record));
}

Json adapt_raw(const Json& input) {
    if (!input.is_object()) fail("editor.invalid_facts", "CXC observations require an object.");
    Json envelope{{"format","cx-editor-facts/1"},{"provider",input.value("provider",string("cxc"))},
        {"language",input.value("language",string("cpp"))},{"documents",Json::object()},{"limitations",Json::array()}};
    for (const char* field : {"snapshot","sourceMaps","nativeFacts","nativeModuleReport","dependencyGraph","implementationNavigation","workspaceCompletions","limitations"})
        if (input.contains(field)) envelope[field] = input.at(field);
    const auto top_encoding = input.value("encoding", string{});
    if (input.contains("documents")) {
        if (!input.at("documents").is_object()) fail("editor.invalid_facts", "CXC documents require an object.");
        for (const auto& [uri, value] : input.at("documents").items()) {
            if (!value.is_object()) fail("editor.invalid_facts", "CXC observation document must be an object.");
            auto doc = value;
            if (auto text = document_text(doc)) doc["sourceText"] = *text;
            const auto encoding = doc.value("encoding", top_encoding);
            for (const string category : {"symbols","diagnostics","types"}) {
                doc[category] = Json::array();
                if (!value.contains(category)) continue;
                if (!value.at(category).is_array()) fail("editor.invalid_facts", "CXC observation category must be an array.");
                for (const auto& record : value.at(category))
                    append_record(envelope, doc, record, category, uri, encoding);
            }
            envelope["documents"][uri] = std::move(doc);
        }
    }
    if (input.contains("records")) {
        if (!input.at("records").is_array()) fail("editor.invalid_facts", "CXC flat records require an array.");
        for (const auto& record : input.at("records")) {
            if (!record.is_object() || !record.contains("uri") || !record.at("uri").is_string() ||
                !record.contains("category") || !record.at("category").is_string()) {
                envelope["limitations"].push_back({{"code","unsupported-cxc-observation"},{"message","Flat record requires URI and category."}});
                continue;
            }
            const auto uri = record.at("uri").get<string>();
            const auto category = record.at("category").get<string>();
            if (category != "symbols" && category != "diagnostics" && category != "types") {
                envelope["limitations"].push_back({{"code","unsupported-cxc-observation"},{"message","Unknown category."},{"uri",uri}});
                continue;
            }
            auto& doc = envelope["documents"][uri];
            if (doc.is_null()) doc = Json::object();
            if (!doc.contains(category)) doc[category] = Json::array();
            append_record(envelope, doc, record, category, uri, doc.value("encoding", top_encoding));
        }
    }
    return envelope;
}
}

Json cxc_editor_facts(const Json& observations) {
    if (observations.is_object()) {
        if (observations.value("format", string{}) == "cx-editor-facts/1")
            return editor::normalize_facts(observations);
        if (observations.value("schema", string{}) == "cx-editor-facts/1") {
            auto envelope = observations;
            envelope["format"] = "cx-editor-facts/1";
            return editor::normalize_facts(envelope);
        }
        if (observations.contains("report") && observations.contains("documents") && observations.contains("snapshot")) {
            const auto directory = observations.value("directory", string{});
            return editor::normalize_facts(editor::cxc_type_facts(observations.at("report"), observations.at("documents"),
                observations.at("snapshot").get<std::uint64_t>(), directory.empty() ? Path{} : path(directory)));
        }
    }
    const auto envelope = adapt_raw(observations);
    auto result = editor::normalize_facts(envelope);
    Json unsupported = Json::array();
    for (const auto& item : envelope.at("limitations"))
        if (item.is_object() && item.value("code", string{}) == "unsupported-cxc-observation") unsupported.push_back(item);
    result["unsupported"] = std::move(unsupported);
    return result;
}
} // namespace cx
