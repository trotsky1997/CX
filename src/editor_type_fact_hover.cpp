// SPDX-License-Identifier: Apache-2.0
#include "editor_type_fact_hover.hpp"
#include "editor_current.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <map>
#include <set>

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

auto position_key(const Json& p) { return std::pair{p.at("line").get<std::uint64_t>(), p.at("character").get<std::uint64_t>()}; }

bool contains_position(const Json& range, const Json& requested) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    const auto start = checked_position(range["start"]);
    const auto end = checked_position(range["end"]);
    if (!start || !end) return false;
    // LSP ranges are half open. A zero-length compiler observation is useful
    // only at the exact position at which the compiler reported it.
    const auto first=position_key(*start),last=position_key(*end),point=position_key(requested);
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

bool plain_hover(const Json& capabilities) {
    const Json* entry = &capabilities;
    for (const char* field : {"textDocument", "hover", "contentFormat"}) {
        if (!entry->is_object() || !entry->contains(field)) return false;
        entry = &entry->at(field);
    }
    if (!entry->is_array()) return false;
    for (const auto& format : *entry) {
        if (format == "plaintext") return true;
        if (format == "markdown") return false;
    }
    return false;
}
struct HoverText {
    string markdown;
    bool plaintext = false;
    std::set<std::pair<string, string>> lines;
};
void append_line(HoverText& out, const string& label, const string& value) {
    if (value.empty() || !out.lines.emplace(label, value).second) return;
    if (!out.markdown.empty()) out.markdown += "\n\n";
    out.markdown += out.plaintext ? label + ": " + value : "**" + label + ":** " + markdown_escape(value);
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

void append_type(HoverText& markdown, const char* label, const Json& type) {
    const auto spelling = type_spelling(type);
    if (!spelling.empty()) append_line(markdown, label, spelling);
}

struct DeclarationStates {
    bool constexpr_yes=false, constexpr_no=false, noexcept_yes=false, noexcept_no=false;
};
std::optional<string> exact_native_declaration_key(const Json& fact,const Json& document) {
    if (!fact.contains("cx") || !fact.at("cx").is_object() ||
        !document.contains("sourceText") || !document.at("sourceText").is_string() ||
        !document.contains("version") || !document.at("version").is_number_integer()) return {};
    const auto& cx=fact.at("cx");
    if (cx.value("origin",string{})!="cxc.editor-facts.v1" ||
        cx.value("observationKind",string{})!="declaration" ||
        cx.value("rangeMeaning",string{})!="compiler-identifier-byte-range" ||
        !cx.contains("entity") || !cx.at("entity").is_object()) return {};
    const auto& entity=cx.at("entity");
    const auto name=string_field(entity,"name");
    if (name.empty() || string_field(entity,"reportUnit").empty() ||
        !entity.contains("reportEntityId") ||
        !nonnegative_integer(entity.at("reportEntityId")) || entity.at("reportEntityId")==0 ||
        !entity.contains("isFunction") || !entity.at("isFunction").is_boolean() ||
        !entity.contains("isVariable") || !entity.at("isVariable").is_boolean() ||
        entity.at("isFunction")==entity.at("isVariable")) return {};
    const auto& text=document.at("sourceText").get_ref<const string&>();
    try {
        const auto& range=fact.at("range");
        const auto begin=position_offset(text,range.at("start")),end=position_offset(text,range.at("end"));
        if (begin>=end || offset_position(text,begin)!=range.at("start") ||
            offset_position(text,end)!=range.at("end") ||
            text.compare(begin,end-begin,name)!=0) return {};
        return Json::array({range,name,entity.at("isFunction")}).dump();
    } catch(const std::exception&) { return {}; }
}
void observe_state(DeclarationStates& states,const Json& fact) {
    const auto& entity=fact.at("cx").at("entity");
    const auto c=entity.value("constexprState",Json{}),n=entity.value("noexceptState",Json{});
    if (c.is_number_integer()) { states.constexpr_yes|=c==2;states.constexpr_no|=c==1; }
    if (entity.at("isFunction")==true && n.is_number_integer()) {
        states.noexcept_yes|=n==2;states.noexcept_no|=n==1;
    }
}

void append_metadata(HoverText& markdown, const Json& metadata, bool constexpr_conflict=false, bool noexcept_conflict=false) {
    if (!metadata.is_object()) return;
    append_line(markdown, "Ownership", string_field(metadata, "ownership"));
    append_line(markdown, "Ownership", string_field(metadata, "ownershipKind"));
    append_line(markdown, "Source", string_field(metadata, "sourceLocation"));
    append_line(markdown, "Source", string_field(metadata, "location"));
    append_line(markdown, "Module", string_field(metadata, "moduleOrigin"));
    append_line(markdown, "Module", string_field(metadata, "module"));
    if(metadata.contains("entity")&&metadata["entity"].is_object()){
        const auto& entity=metadata["entity"];
        const auto c=entity.value("constexprState",Json{}),n=entity.value("noexceptState",Json{});
        if (constexpr_conflict) append_line(markdown,"Declaration","constexpr differs across compiler contexts");
        else if(c.is_number_integer() && c==2)append_line(markdown,"Declaration","constexpr");
        if (noexcept_conflict) append_line(markdown,"Exception specification","noexcept differs across compiler contexts");
        else if(n.is_number_integer() && n==2)append_line(markdown,"Exception specification","noexcept");
        auto flags=entity.value("storageFlags",0);
        if(flags&1)append_line(markdown,"Storage","static");
        if(flags&2)append_line(markdown,"Storage","extern");
        if(flags&4)append_line(markdown,"Storage","thread_local");
        if(flags&8)append_line(markdown,"Storage","member");
    }
}
} // namespace

Json type_fact_hover(const Json& facts, const string& requested_uri, const Json& position,
                     const Json& capabilities) {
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

    // Group only exact written native declarations at this position. Unknown
    // or absent states are not negative evidence; distinct source ranges and
    // unverified legacy metadata do not establish a native conflict.
    std::map<string, DeclarationStates> states;
    for (const auto& fact : (*document)["types"]) {
        if (!fact.is_object() || !fact.contains("range") || !contains_position(fact["range"],*requested)) continue;
        if (const auto key=exact_native_declaration_key(fact,*document))
            observe_state(states[*key],fact);
    }
    HoverText markdown;
    markdown.plaintext = plain_hover(capabilities);
    std::optional<Json> result_range;
    for (const auto& fact : (*document)["types"]) {
        if (!fact.is_object() || !fact.contains("range") || !contains_position(fact["range"], *requested)) continue;
        const auto previous_size = markdown.markdown.size();
        append_type(markdown, "Declared type", fact.value("declared", Json{}));
        append_type(markdown, "Inferred type", fact.value("computed", Json{}));
        append_type(markdown, "Expected type", fact.value("expected", Json{}));
        if (fact.contains("ownership")) append_metadata(markdown, fact["ownership"]);
        if (fact.contains("cx")) {
            bool constexpr_conflict=false,noexcept_conflict=false;
            if (const auto key=exact_native_declaration_key(fact,*document)) {
                const auto& observed=states.at(*key);
                constexpr_conflict=observed.constexpr_yes&&observed.constexpr_no;
                noexcept_conflict=observed.noexcept_yes&&observed.noexcept_no;
            }
            append_metadata(markdown,fact["cx"],constexpr_conflict,noexcept_conflict);
        }
        if (markdown.markdown.size() != previous_size) {
            const auto& range = fact["range"];
            // Prefer a more specific explicitly reported span when it is
            // contained in the current displayed span. Do not synthesize one.
            if (!result_range ||
                (position_key(range.at("start")) >= position_key(result_range->at("start")) &&
                 position_key(range.at("end")) <= position_key(result_range->at("end"))))
                result_range = range;
        }
    }
    if (markdown.markdown.empty()) return nullptr;
    Json hover{{"contents", {{"kind", markdown.plaintext ? "plaintext" : "markdown"}, {"value", markdown.markdown}}}};
    if (result_range) hover["range"] = *result_range;
    return hover;
}
} // namespace cx::editor
