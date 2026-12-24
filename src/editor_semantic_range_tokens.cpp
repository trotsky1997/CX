// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_range_tokens.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace cx::editor {
namespace {
struct Segment {
    std::size_t line;
    std::size_t character;
    std::size_t length;
    std::size_t type;
    std::size_t modifiers;
};

const Json* find_document(const Json& documents, const string& uri) {
    if (!documents.is_object()) return nullptr;
    const auto key = document_uri_key(uri);
    for (auto it = documents.begin(); it != documents.end(); ++it)
        if (it.key() == uri || document_uri_key(it.key()) == key) return &it.value();
    return nullptr;
}

std::size_t nonnegative_size(const Json& value, const char* what) {
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0))
        throw RpcFault(-32602, string("Invalid semantic token ") + what);
    const auto n = value.get<std::uint64_t>();
    if (n > std::numeric_limits<std::size_t>::max())
        throw RpcFault(-32602, string("Semantic token ") + what + " is out of bounds");
    return static_cast<std::size_t>(n);
}

Json get_range(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key)) throw RpcFault(-32603, "Normalized semantic token is missing a range");
    const auto& value = obj[key];
    if (!value.is_object() || !value.contains("start") || !value.contains("end"))
        throw RpcFault(-32603, "Normalized semantic token range is malformed");
    return value;
}

void check_position_shape(const Json& p) {
    if (!p.is_object() || !p.contains("line") || !p.contains("character"))
        throw RpcFault(-32602, "CXLSP requires a complete semantic token range");
    (void)nonnegative_size(p["line"], "line");
    (void)nonnegative_size(p["character"], "character");
}
}

Json semantic_tokens_range(Session& session, const Json& params) {
    if (!params.is_object() || !params.contains("textDocument") || !params["textDocument"].is_object() ||
        !params["textDocument"].contains("uri") || !params["textDocument"]["uri"].is_string())
        throw RpcFault(-32602, "CXLSP requires textDocument.uri");
    if (!params.contains("range") || !params["range"].is_object() ||
        !params["range"].contains("start") || !params["range"].contains("end"))
        throw RpcFault(-32602, "CXLSP requires a semantic token range");
    const auto& requested = params["range"];
    check_position_shape(requested["start"]);
    check_position_shape(requested["end"]);
    const auto uri = params["textDocument"]["uri"].get<string>();
    const auto* open = find_document(session.documents, uri);
    if (!open || !open->is_object() || !open->contains("text") || !(*open)["text"].is_string())
        throw RpcFault(-32602, "Document is not open", {{"uri", uri}});
    if (params["textDocument"].contains("version") && open->contains("version") &&
        params["textDocument"]["version"] != (*open)["version"])
        throw RpcFault(-32802, "Document request version is stale", {{"uri", uri}, {"version", (*open)["version"]}});

    const auto& text = (*open)["text"].get_ref<const string&>();
    std::size_t range_begin, range_end;
    try {
        range_begin = position_offset(text, requested["start"]);
        range_end = position_offset(text, requested["end"]);
    } catch (const std::exception&) {
        throw RpcFault(-32602, "Semantic token range is outside the document");
    }
    if (range_end < range_begin) throw RpcFault(-32602, "Semantic token range end precedes its start");

    const Json* facts=current_editor_provider_document(session,uri);
    if(!facts||!facts->contains("semantic")){
        if(session.local_provider)facts=find_document(session.local_documents,uri);
        else if(session.facts.is_object()&&session.facts.contains("documents"))
            facts=find_document(session.facts["documents"],uri);
    }
    if(facts&&facts->contains("version")&&open->contains("version")&&facts->at("version")!=open->at("version"))
        facts=nullptr;
    if (!facts || !facts->is_object() || !facts->contains("semantic") || !(*facts)["semantic"].is_array())
        return Json::array();

    std::vector<Segment> segments;
    for (const auto& token : (*facts)["semantic"]) {
        if (!token.is_object()) throw RpcFault(-32603, "Normalized semantic token is malformed");
        const auto token_range = get_range(token, "range");
        check_position_shape(token_range["start"]);
        check_position_shape(token_range["end"]);
        std::size_t token_begin, token_end, type, modifiers;
        try {
            token_begin = position_offset(text, token_range["start"]);
            token_end = position_offset(text, token_range["end"]);
        } catch (const std::exception&) {
            throw RpcFault(-32603, "Normalized semantic token range is outside the document");
        }
        if (token_end < token_begin) throw RpcFault(-32603, "Normalized semantic token range is reversed");
        if (!token.contains("type") || !token.contains("modifiers"))
            throw RpcFault(-32603, "Normalized semantic token is missing type or modifiers");
        type = nonnegative_size(token["type"], "type");
        modifiers = nonnegative_size(token["modifiers"], "modifiers");
        const auto begin = std::max(token_begin, range_begin);
        const auto end = std::min(token_end, range_end);
        if (begin >= end) continue;

        // LSP tokens cannot span lines. Split clipped byte ranges by line and
        // convert each boundary through the existing UTF-16 position helper.
        std::size_t line_start = begin ? text.rfind('\n',begin-1) : string::npos;
        line_start = line_start == string::npos ? 0 : line_start + 1;
        while (line_start < end) {
            const auto newline = text.find('\n', line_start);
            auto line_end = newline == string::npos ? text.size() : newline;
            if(line_end>line_start&&text[line_end-1]=='\r')--line_end;
            const auto part_begin = std::max(begin, line_start);
            const auto part_end = std::min(end, line_end);
            if (part_begin < part_end) {
                const auto p_begin = offset_position(text, part_begin);
                const auto p_end = offset_position(text, part_end);
                const auto line = p_begin["line"].get<std::size_t>();
                const auto character = p_begin["character"].get<std::size_t>();
                const auto finish = p_end["character"].get<std::size_t>();
                if (finish > character) segments.push_back({line, character, finish - character, type, modifiers});
            }
            if (newline == string::npos || newline >= end) break;
            line_start = newline + 1;
        }
    }

    std::sort(segments.begin(), segments.end(), [](const Segment& a, const Segment& b) {
        return std::tie(a.line, a.character, a.length, a.type, a.modifiers) <
               std::tie(b.line, b.character, b.length, b.type, b.modifiers);
    });
    Json data = Json::array();
    std::size_t previous_line = 0, previous_character = 0;
    for (const auto& token : segments) {
        if (token.line < previous_line || (token.line == previous_line && token.character < previous_character))
            throw RpcFault(-32603, "Normalized semantic tokens are not orderable");
        data.push_back(token.line - previous_line);
        data.push_back(token.line == previous_line ? token.character - previous_character : token.character);
        data.push_back(token.length);
        data.push_back(token.type);
        data.push_back(token.modifiers);
        previous_line = token.line;
        previous_character = token.character;
    }
    return data;
}

} // namespace cx::editor
