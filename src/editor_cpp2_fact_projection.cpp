// SPDX-License-Identifier: Apache-2.0
#include "editor_cpp2_fact_projection.hpp"
#include "editor_current.hpp"
#include "cxlint.hpp"

#include <algorithm>
#include <map>
#include <string_view>

namespace cx::editor {
namespace {

constexpr std::size_t max_mappings = 4096;

std::size_t line_number(const Json& number) {
    if (!number.is_number_integer() ||
        (!number.is_number_unsigned() && number.get<std::int64_t>() <= 0) ||
        !number.get<std::uint64_t>() || number.get<std::uint64_t>() > 1000000)
        throw RpcFault(-32602, "Cpp2 physical line numbers must be positive and bounded");
    return number.get<std::size_t>() - 1;
}

std::vector<std::size_t> line_starts(const string& text) {
    std::vector<std::size_t> result{0};
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        if (text[i] == '\r' || text[i] == '\n') result.push_back(i + 1);
    }
    return result;
}

using IdentifierKey = std::pair<std::size_t, std::string_view>;
std::map<IdentifierKey, const lint::Token*> identifiers(
    const lint::Lexed& source, const std::vector<std::size_t>& starts) {
    std::map<IdentifierKey, const lint::Token*> result;
    for (const auto& token : source.tokens) {
        if (token.kind != lint::TokenKind::identifier) continue;
        const auto first_after = std::upper_bound(starts.begin(), starts.end(), token.offset);
        const auto line = static_cast<std::size_t>(first_after - starts.begin() - 1);
        auto [item, inserted] = result.emplace(IdentifierKey{line, token.text}, &token);
        if (!inserted) item->second = nullptr;
    }
    return result;
}

} // namespace

void project_cpp2_line_maps(Json& facts, const Json& documents, const Json& maps) {
    if (!maps.is_array() || maps.size() > 64)
        throw RpcFault(-32602, "cpp2LineMaps must be a bounded array");
    Json projected = Json::array();
    for (const auto& map : maps) {
        if (!map.is_object() || !map.contains("generatedUri") || !map["generatedUri"].is_string() ||
            !map.contains("originalUri") || !map["originalUri"].is_string() ||
            !map.contains("lines") || !map["lines"].is_array() || map["lines"].size() > max_mappings)
            throw RpcFault(-32602, "Cpp2 line maps require generated/original URIs and one-based pairs");
        const auto generated = document_uri_key(map["generatedUri"].get<string>());
        const auto original = document_uri_key(map["originalUri"].get<string>());
        if (generated == original || !generated.starts_with("file:") || !original.starts_with("file:") ||
            (!original.ends_with(".cpp2") && !original.ends_with(".h2")))
            throw RpcFault(-32602, "Cpp2 line maps require distinct local generated and Cpp2 original documents");
        const auto* generated_input = editor_document(documents, generated);
        const auto* original_input = editor_document(documents, original);
        if (!generated_input || !original_input)
            throw RpcFault(-32602, "Cpp2 line maps require both current document bindings");
        const auto* generated_facts = editor_document(facts["documents"], generated);
        if (!generated_facts || !generated_facts->contains("types")) continue;

        const auto& original_text = original_input->at("text").get_ref<const string&>();
        const auto& generated_text = generated_input->at("text").get_ref<const string&>();
        const auto original_starts = line_starts(original_text);
        const auto generated_starts = line_starts(generated_text);
        std::map<std::size_t, std::size_t> lines;
        for (const auto& row : map["lines"]) {
            if (!row.is_array() || row.size() != 2)
                throw RpcFault(-32602, "A Cpp2 physical line pair requires generated and original numbers");
            const auto from = line_number(row[0]), to = line_number(row[1]);
            if (from >= generated_starts.size() || to >= original_starts.size())
                throw RpcFault(-32602, "Cpp2 physical line map is outside the bound source");
            const auto [entry, inserted] = lines.emplace(from, to);
            if (!inserted && entry->second != to)
                throw RpcFault(-32602, "Conflicting Cpp2 physical line origins");
        }
        const auto lexical = lint::lex(original_text);
        if (lexical.error) continue;
        const auto names = identifiers(lexical, original_starts);
        auto& original_facts = facts["documents"][original];
        if (original_facts.is_null()) {
            original_facts = {{"version", original_input->at("version")}, {"language", "cpp2"},
                              {"sourceText", original_text}, {"types", Json::array()}};
        }
        for (const auto& row : generated_facts->at("types")) {
            if (!row.contains("range") || !row.contains("cx") || !row["cx"].is_object() ||
                row["cx"].value("rangeMeaning", string{}) != "compiler-identifier-byte-range") continue;
            const auto& range = row["range"];
            const auto line = range["start"]["line"].get<std::size_t>();
            const auto origin = lines.find(line);
            if (origin == lines.end() || range["end"]["line"] != line) continue;
            const auto begin = position_offset(generated_text, range["start"]);
            const auto end = position_offset(generated_text, range["end"]);
            if (end <= begin) continue;
            const auto name = std::string_view(generated_text).substr(begin, end - begin);
            const auto found = names.find({origin->second, name});
            if (found == names.end() || !found->second) continue;
            const auto& token = *found->second;
            Json span{{"generatedUri", generated}, {"generatedRange", range}, {"originalUri", original},
                {"originalRange", {{"start", offset_position(original_text, token.offset)},
                                   {"end", offset_position(original_text, token.offset + token.text.size())}}}};
            if (projected.size() == max_mappings) throw RpcFault(-32602, "Too many exact Cpp2 identifier mappings");
            if (std::find(projected.begin(), projected.end(), span) == projected.end())
                projected.push_back(std::move(span));
        }
    }
    if (!projected.empty()) facts["sourceMaps"] = std::move(projected);
}

} // namespace cx::editor
