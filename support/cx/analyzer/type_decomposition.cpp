// SPDX-License-Identifier: Apache-2.0
#include "type_decomposition.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace cx::analyzer {
namespace {

bool type_id(const Json& value) {
    return value.is_string() || value.is_number_integer();
}

const Json* reference(const Json& value) {
    if (type_id(value)) return &value;
    if (!value.is_object()) return nullptr;
    if (value.contains("type") && type_id(value.at("type"))) return &value.at("type");
    if (value.contains("typeId") && type_id(value.at("typeId"))) return &value.at("typeId");
    return nullptr;
}

std::string normalized(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return c == '_' ? '-' : static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string kind_name(const Json& row) {
    if (row.contains("typeKindName") && row.at("typeKindName").is_string())
        return normalized(row.at("typeKindName").get<std::string>());
    if (!row.contains("kind")) return {};
    const auto& kind = row.at("kind");
    if (kind.is_string()) return normalized(kind.get<std::string>());
    // Numeric kind values are the same report-local CXC TypeKind values.
    constexpr const char* names[] = {
        "fundamental", "class", "enum", "template-parameter",
        "template-template-parameter", "pointer", "lvalue-reference",
        "rvalue-reference", "member-pointer", "array", "function", "value",
        "pack", "expansion", "template", "bound-pack", "vector", "complex",
        "block-pointer", "mode", "bit-int"
    };
    if (kind.is_number_integer())
        for (std::size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
            if (kind == i) return names[i];
    return {};
}

bool indirect(const std::string& kind) {
    return kind == "pointer" || kind == "block-pointer" ||
        kind == "lvalue-reference" || kind == "rvalue-reference" ||
        kind == "member-pointer" || kind == "array" ||
        kind == "constant-array" || kind == "incomplete-array" ||
        kind == "dependent-sized-array" || kind == "variable-array" ||
        kind == "vector" || kind == "ext-vector" || kind == "extended-vector" ||
        kind == "dependent-vector";
}

bool array_kind(const std::string& kind) {
    return kind == "array" || kind == "constant-array" || kind == "incomplete-array" ||
        kind == "dependent-sized-array" || kind == "variable-array";
}

bool vector_kind(const std::string& kind) {
    return kind == "vector" || kind == "ext-vector" || kind == "extended-vector" ||
        kind == "dependent-vector";
}

bool terminal(const std::string& kind) {
    return kind == "fundamental" || kind == "class" || kind == "builtin" || kind == "record" || kind == "enum" ||
        kind == "enumeration" || kind == "function" || kind == "atomic" ||
        kind == "complex" || kind == "template-parameter" || kind == "dependent" ||
        kind == "void" || kind == "typedef" || kind == "elaborated" ||
        kind == "template-template-parameter" || kind == "value" || kind == "pack" ||
        kind == "expansion" || kind == "template" || kind == "bound-pack" ||
        kind == "mode" || kind == "bit-int";
}

Json field_or_null(const Json& row, const char* field) {
    return row.contains(field) ? row.at(field) : Json(nullptr);
}

Json declared_qualifiers(const Json& cv) {
    if (cv.is_number_integer()) {
        if (cv == 0) return "none";
        if (cv == 1) return "const";
        if (cv == 2) return "volatile";
        if (cv == 3) return "const volatile";
    } else if (cv.is_string() && (cv == "none" || cv == "const" ||
               cv == "volatile" || cv == "const volatile")) {
        return cv;
    }
    return nullptr;
}

Json bound_shape(const Json& row, bool vector) {
    const char* kind_field = vector ? "vectorBoundKind" : "arrayBoundKind";
    const char* value_field = vector ? "vectorBound" : "arrayBound";
    Json attributes = field_or_null(row, "typeAttributes");
    Json kind = attributes.is_object() ? field_or_null(attributes, kind_field) : Json(nullptr);
    Json value = attributes.is_object() ? field_or_null(attributes, value_field) : Json(nullptr);
    Json shape = {{"kind", kind}, {"bound", value}};
    if (attributes.is_object() && attributes.contains("variablyModified"))
        shape["variablyModified"] = attributes.at("variablyModified");
    return shape;
}

// Bound values and discriminants are retained verbatim, including zero and
// string-valued bounds. An absent discriminator never implies a known bound.
bool complete_shape(const Json& shape) {
    const auto& kind = shape.at("kind");
    if (!kind.is_string()) return false;
    const auto name = normalized(kind.get<std::string>());
    if (name == "known" || name == "constant" || name == "zero")
        return !shape.at("bound").is_null();
    if (name == "unknown" || name == "incomplete" || name == "dependent" ||
        name == "runtime" || name == "variable" || name == "star" || name == "star-sized")
        return false;
    return false;
}

} // namespace

Json type_decomposition(Json root, Json records, bool graph_truncated) {
    // Accept both the flat types array and the nodes array returned by a graph.
    if (records.is_object()) {
        if (records.contains("nodes")) {
            Json rows = records.at("nodes");
            records = std::move(rows);
        } else if (records.contains("types")) {
            Json rows = records.at("types");
            records = std::move(rows);
        }
    }
    std::map<Json, const Json*> nodes;
    std::set<Json> duplicates;
    if (records.is_array()) {
        for (const auto& row : records) {
            if (!row.is_object() || !row.contains("id") || !type_id(row.at("id"))) continue;
            const Json* record = &row;
            if (row.contains("record") && row.at("record").is_object()) record = &row.at("record");
            if (!nodes.emplace(row.at("id"), record).second) duplicates.insert(row.at("id"));
        }
    }

    Json result = {{"kind", "cx.native-type-decomposition/1"}, {"typeId", root},
        {"graphTruncated", graph_truncated}, {"status", "available"},
        {"topLevelCv", nullptr}, {"layers", Json::array()},
        {"arrayDimensions", Json::array()}, {"vectorShapes", Json::array()},
        {"identityPath", Json::array()}, {"qualificationPath", Json::array()},
        {"underlyingTypeId", nullptr}, {"underlyingRecord", nullptr}, {"issues", Json::array()}};
    auto issue = [&](const char* reason, const Json& id) {
        result["status"] = "partial";
        result["issues"].push_back(Json{{"reason", reason}, {"typeId", id}});
    };
    const auto* root_id = reference(root);
    if (!root_id) {
        issue("missing-type-reference", root);
        return result;
    }
    Json current = *root_id;
    result["typeId"] = current;
    std::set<Json> visited;
    constexpr std::size_t max_layers = 256;
    for (;;) {
        if (!visited.insert(current).second) {
            issue("type-cycle", current);
            result["stoppedAt"] = current;
            break;
        }
        if (duplicates.contains(current)) {
            issue("duplicate-type-id", current);
            result["stoppedAt"] = current;
            break;
        }
        const auto found = nodes.find(current);
        if (found == nodes.end()) {
            issue(graph_truncated ? "type-record-outside-graph" : "type-record-unavailable", current);
            result["stoppedAt"] = current;
            break;
        }
        const auto& row = *found->second;
        const auto kind = kind_name(row);
        if (indirect(kind) && result.at("layers").size() >= max_layers) {
            issue("type-depth-limit", current);
            result["stoppedAt"] = current;
            break;
        }
        if (result.at("identityPath").empty()) {
            result["topLevelCv"] = field_or_null(row, "cv");
            if (kind == "lvalue-reference" || kind == "rvalue-reference") {
                result["referenceKind"] = kind;
                const auto* referred = row.contains("element") ? reference(row.at("element")) : nullptr;
                result["referencedTypeId"] = referred ? *referred : Json(nullptr);
            }
        }
        result["identityPath"].push_back(current);
        const Json cv = field_or_null(row, "cv");
        result["qualificationPath"].push_back(Json{{"typeId", current}, {"kind", kind},
            {"cv", cv}, {"declaredQualifiers", declared_qualifiers(cv)}});
        if (!indirect(kind)) {
            result["underlyingTypeId"] = current;
            result["underlyingRecord"] = row;
            if (!terminal(kind)) issue("unknown-type-kind", current);
            break;
        }
        Json layer = {{"typeId", current}, {"kind", kind},
            {"cv", field_or_null(row, "cv")}, {"refQualifier", field_or_null(row, "refQualifier")},
            {"element", field_or_null(row, "element")}};
        if (row.contains("typeAttributes")) layer["typeAttributes"] = row.at("typeAttributes");
        if (kind == "member-pointer") {
            layer["owner"] = field_or_null(row, "owner");
            const auto* owner = reference(layer.at("owner"));
            if (!owner) {
                layer["ownerStatus"] = "unresolved";
                issue("missing-member-owner", current);
            } else {
                const Json owner_id = *owner;
                layer["ownerTypeId"] = owner_id;
                const auto owner_record = nodes.find(owner_id);
                if (owner_record == nodes.end() || duplicates.contains(owner_id)) {
                    layer["ownerStatus"] = "unresolved";
                    issue(duplicates.contains(owner_id) ? "duplicate-owner-id" : "owner-record-unavailable", owner_id);
                } else {
                    layer["ownerStatus"] = "resolved";
                    layer["ownerRecord"] = *owner_record->second;
                }
            }
        }
        if (array_kind(kind) || vector_kind(kind)) {
            const bool vector = vector_kind(kind);
            Json shape = bound_shape(row, vector);
            shape["typeId"] = current;
            layer[vector ? "vectorShape" : "arrayDimension"] = shape;
            result[vector ? "vectorShapes" : "arrayDimensions"].push_back(shape);
            if (!complete_shape(shape)) issue(vector ? "incomplete-vector-bound" : "incomplete-array-bound", current);
        }
        result["layers"].push_back(std::move(layer));
        const auto* next = row.contains("element") ? reference(row.at("element")) : nullptr;
        if (!next) {
            issue("missing-element-reference", current);
            result["stoppedAt"] = current;
            break;
        }
        current = *next;
    }
    return result;
}

} // namespace cx::analyzer
