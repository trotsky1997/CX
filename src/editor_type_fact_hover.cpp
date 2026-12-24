// SPDX-License-Identifier: Apache-2.0
#include "editor_type_fact_hover.hpp"
#include "editor_current.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace cx::editor {
namespace {
std::optional<std::uint64_t> nonnegative_integer(const Json& value) {
    if (!value.is_number_integer()) return std::nullopt;
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    const auto number = value.get<std::int64_t>();
    if (number < 0) return std::nullopt;
    return static_cast<std::uint64_t>(number);
}

std::optional<Json> checked_position(const Json& value) {
    if (!value.is_object() || !value.contains("line") || !value.contains("character")) return std::nullopt;
    const auto line = nonnegative_integer(value["line"]);
    const auto character = nonnegative_integer(value["character"]);
    if (!line || !character) return std::nullopt;
    return Json{{"line", *line}, {"character", *character}};
}

bool contains_position(const Json& range, const Json& requested) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    const auto start = checked_position(range["start"]);
    const auto end = checked_position(range["end"]);
    if (!start || !end) return false;
    // LSP ranges are half open. A zero-length compiler observation is useful
    // only at the exact position at which the compiler reported it.
    auto key=[](const Json& p){return std::pair{p.at("line").get<std::uint64_t>(),p.at("character").get<std::uint64_t>()};};
    const auto first=key(*start),last=key(*end),point=key(requested);
    return first==last?point==first:first<=point&&point<last;
}

string markdown_escape(const string& input) {
    string escaped;
    escaped.reserve(input.size() * 2);
    for (const char ch : input) {
        if (ch == '\\' || ch == '`' || ch == '*' || ch == '_' || ch == '{' || ch == '}' ||
            ch == '[' || ch == ']' || ch == '(' || ch == ')' || ch == '#' || ch == '+' ||
            ch == '-' || ch == '.' || ch == '!' || ch == '|') escaped.push_back('\\');
        escaped.push_back(ch);
    }
    return escaped;
}

void append_line(string& out, const string& label, const string& value) {
    if (value.empty()) return;
    if (!out.empty()) out += "\n\n";
    out += "**" + label + ":** " + markdown_escape(value);
}

string string_field(const Json& object, const char* field) {
    return object.is_object() && object.contains(field) && object[field].is_string()
        ? object[field].get<string>() : string{};
}

string type_spelling(const Json& type) {
    if (type.is_string()) return type.get<string>();
    const auto cpp=string_field(type,"cppSpelling");
    return cpp.empty()?string_field(type, "spelling"):cpp;
}

void append_type(string& markdown, const char* label, const Json& type) {
    const auto spelling = type_spelling(type);
    if (!spelling.empty()) append_line(markdown, label, spelling);
}

void append_metadata(string& markdown, const Json& metadata) {
    if (!metadata.is_object()) return;
    append_line(markdown, "Ownership", string_field(metadata, "ownership"));
    append_line(markdown, "Ownership", string_field(metadata, "ownershipKind"));
    append_line(markdown, "Source", string_field(metadata, "sourceLocation"));
    append_line(markdown, "Source", string_field(metadata, "location"));
    append_line(markdown, "Module", string_field(metadata, "moduleOrigin"));
    append_line(markdown, "Module", string_field(metadata, "module"));
    if(metadata.contains("entity")&&metadata["entity"].is_object()){
        const auto& entity=metadata["entity"];
        if(entity.value("constexprState",0)==2)append_line(markdown,"Declaration","constexpr");
        if(entity.value("noexceptState",0)==2)append_line(markdown,"Exception specification","noexcept");
        auto flags=entity.value("storageFlags",0);
        if(flags&1)append_line(markdown,"Storage","static");
        if(flags&2)append_line(markdown,"Storage","extern");
        if(flags&4)append_line(markdown,"Storage","thread_local");
        if(flags&8)append_line(markdown,"Storage","member");
    }
}
} // namespace

Json type_fact_hover(const Json& facts, const string& requested_uri, const Json& position) {
    const auto requested = checked_position(position);
    if (!requested || !facts.is_object() || !facts.contains("documents") || !facts["documents"].is_object()) return nullptr;
    const auto uri = document_uri_key(requested_uri);
    const Json* document = nullptr;
    for (auto it = facts["documents"].begin(); it != facts["documents"].end(); ++it) {
        if (document_uri_key(it.key()) == uri) {
            document = &it.value();
            break;
        }
    }
    if (!document || !document->is_object() || !document->contains("types") || !(*document)["types"].is_array()) return nullptr;

    string markdown;
    std::optional<Json> result_range;
    for (const auto& fact : (*document)["types"]) {
        if (!fact.is_object() || !fact.contains("range") || !contains_position(fact["range"], *requested)) continue;
        const auto previous_size = markdown.size();
        append_type(markdown, "Declared type", fact.value("declared", Json{}));
        append_type(markdown, "Inferred type", fact.value("computed", Json{}));
        append_type(markdown, "Expected type", fact.value("expected", Json{}));
        if (fact.contains("ownership")) append_metadata(markdown, fact["ownership"]);
        if (fact.contains("cx")) append_metadata(markdown, fact["cx"]);
        if (markdown.size() != previous_size && !result_range) result_range = fact["range"];
    }
    if (markdown.empty()) return nullptr;
    Json hover{{"contents", {{"kind", "markdown"}, {"value", markdown}}}};
    if (result_range) hover["range"] = *result_range;
    return hover;
}
} // namespace cx::editor
