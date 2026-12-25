// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "analyzer_project.hpp"
#include <optional>

namespace cx {
// Cpp2Translation::describe stores the actual source map on the matching
// frontend input, not directly on the build unit. Headers and their separate
// definitions are not aliases for the selected generated translation unit.
inline std::optional<string> cpp2_compile_material_map(const Path& root, const Json& entry) {
    auto absolute = [&](const string& value) {
        const auto file = path(value);
        return (file.is_absolute() ? file : root / file).lexically_normal();
    };
    std::optional<Path> direct;
    if (entry.contains("sourceMap") && entry.at("sourceMap").is_string())
        direct = absolute(entry.at("sourceMap").get<string>());
    if (!entry.contains("frontend")) {
        if (direct && direct->extension() == ".cxmap") return u8(*direct);
        return std::nullopt;
    }
    const auto& frontend = entry.at("frontend");
    if (!frontend.is_object() || frontend.value("sourceMapFormat", string{}) != "cx.cpp2.lines/1" ||
        !frontend.contains("inputs") || !frontend.at("inputs").is_array() ||
        !entry.contains("source") || !entry.at("source").is_string() ||
        !entry.contains("generatedSource") || !entry.at("generatedSource").is_string()) return std::nullopt;
    const auto original = absolute(entry.at("source").get<string>());
    const auto generated = absolute(entry.at("generatedSource").get<string>());
    if (entry.contains("compilerSource") &&
        (!entry.at("compilerSource").is_string() || absolute(entry.at("compilerSource").get<string>()) != generated))
        return std::nullopt;
    std::optional<Path> selected;
    for (const auto& input : frontend.at("inputs")) {
        if (!input.is_object() || !input.contains("source") || !input.at("source").is_string() ||
            !input.contains("generated") || !input.at("generated").is_string() ||
            absolute(input.at("source").get<string>()) != original ||
            absolute(input.at("generated").get<string>()) != generated) continue;
        if (!input.contains("sourceMap") || !input.at("sourceMap").is_string()) return std::nullopt;
        const auto map = absolute(input.at("sourceMap").get<string>());
        if (map.extension() != ".cxmap" || (selected && *selected != map)) return std::nullopt;
        selected = map;
    }
    if (!selected || (direct && *direct != *selected)) return std::nullopt;
    return u8(*selected);
}

// At publication, capture only the actual generated frontend artifact named
// by the build unit. The editor consumes recorded bytes, never opens a path
// supplied by a remote/imported report.
inline void append_cpp2_compile_materials(const Path& root, Json& entry) {
    if (entry.value("language", string{}) != "cpp2" || !entry.contains("source") ||
        !entry.at("source").is_string()) return;
    if (!entry.contains("inputMaterials")) entry["inputMaterials"] = Json::array();
    if (!entry.at("inputMaterials").is_array()) return;
    for (auto original : analyzer_input_materials(root, {entry.at("source").get<string>()})) {
        original["role"] = "original-Cpp2-input";
        entry["inputMaterials"].push_back(std::move(original));
    }
    const auto file = cpp2_compile_material_map(root, entry);
    if (!file) return;
    entry["sourceMap"] = *file;
    for (auto map : analyzer_input_materials(root, {*file})) {
        map["role"] = "cpp2-source-line-map";
        entry["inputMaterials"].push_back(std::move(map));
    }
}
// A semantic refresh does not regenerate Cpp2 frontend artifacts. Preserve
// only previously recorded exact material if the original, generated source
// and selected map still have their prior bytes on disk.
inline Json refreshed_cpp2_compile_materials(const Path& root, const Json& previous,
                                             const Json& source_text, Json observed) {
    if (previous.value("language", string{}) != "cpp2" ||
        !previous.contains("sourceText") || !source_text.is_string() ||
        previous.at("sourceText") != source_text ||
        !previous.contains("inputMaterials") || !previous.at("inputMaterials").is_array() ||
        !previous.contains("source") || !previous.at("source").is_string() ||
        !previous.contains("generatedSource") || !previous.at("generatedSource").is_string()) return observed;
    const auto selected = cpp2_compile_material_map(root, previous);
    if (!selected) return observed;
    auto absolute = [&](const string& value) {
        const auto file = path(value);
        return (file.is_absolute() ? file : root / file).lexically_normal();
    };
    const auto original = absolute(previous.at("source").get<string>());
    const auto generated = absolute(previous.at("generatedSource").get<string>());
    const auto map = absolute(*selected);
    if (original == generated || original == map || generated == map) return observed;
    const Json generated_record = {{"path",u8(generated)},{"state","file"},{"text",source_text}};
    if (!analyzer_input_changes(root, Json::array({generated_record})).empty()) return observed;
    Json retained = Json::array();
    for (const auto& [role, expected] : {std::pair{"original-Cpp2-input",original},
                                         std::pair{"cpp2-source-line-map",map}}) {
        const Json* found = nullptr;
        for (const auto& input : previous.at("inputMaterials")) {
            if (!input.is_object() || input.value("role", string{}) != role) continue;
            if (!input.contains("path") || !input.at("path").is_string() ||
                absolute(input.at("path").get<string>()) != expected) continue;
            if (input.value("state", string{}) != "file" || !input.contains("text") ||
                !input.at("text").is_string() ||
                (found && found->at("text") != input.at("text"))) return observed;
            found = &input;
        }
        if (!found) return observed;
        retained.push_back(*found);
    }
    if (!analyzer_input_changes(root, retained).empty()) return observed;
    for (const auto& input : retained) observed.push_back(input);
    return observed;
}

} // namespace cx
