// SPDX-License-Identifier: Apache-2.0
#include "callable_signature.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>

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

enum class TypeKind { other, pointer, lvalue_reference, rvalue_reference,
                      member_pointer, function, block_pointer };

TypeKind named_kind(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return c == '_' ? '-' : static_cast<char>(std::tolower(c));
    });
    if (name == "pointer") return TypeKind::pointer;
    if (name == "lvalue-reference") return TypeKind::lvalue_reference;
    if (name == "rvalue-reference") return TypeKind::rvalue_reference;
    if (name == "member-pointer") return TypeKind::member_pointer;
    if (name == "function") return TypeKind::function;
    if (name == "block-pointer") return TypeKind::block_pointer;
    return TypeKind::other;
}

TypeKind type_kind(const Json& row) {
    if (row.contains("typeKindName") && row.at("typeKindName").is_string())
        return named_kind(row.at("typeKindName").get<std::string>());
    if (row.contains("kind") && row.at("kind").is_number_integer()) {
        const auto& kind = row.at("kind");
        // Compare as JSON to avoid narrowing an arbitrary report integer.
        if (kind == 5) return TypeKind::pointer;
        if (kind == 6) return TypeKind::lvalue_reference;
        if (kind == 7) return TypeKind::rvalue_reference;
        if (kind == 8) return TypeKind::member_pointer;
        if (kind == 10) return TypeKind::function;
        if (kind == 18) return TypeKind::block_pointer;
        return TypeKind::other;
    }
    if (row.contains("kind") && row.at("kind").is_string())
        return named_kind(row.at("kind").get<std::string>());
    return TypeKind::other;
}

using Nodes = std::map<Json, const Json*>;

Json resolve(const Json* value, const Nodes& nodes, bool graph_truncated) {
    const Json* id = value ? reference(*value) : nullptr;
    if (!id) return Json{{"status", "unresolved"}, {"reason", "missing-type-reference"}};
    auto found = nodes.find(*id);
    if (found == nodes.end())
        return Json{{"status", graph_truncated ? "limited" : "unresolved"},
                    {"reason", graph_truncated ? "type-record-outside-graph" : "type-record-unavailable"},
                    {"typeId", *id}};
    return Json{{"status", "resolved"}, {"typeId", *id}, {"record", *found->second}};
}

} // namespace

Json callable_signature(const Json& root, const Json& records, bool graph_truncated) {
    Nodes nodes;
    for (const auto& row : records) {
        if (row.is_object() && row.contains("id") && type_id(row.at("id")))
            nodes.emplace(row.at("id"), &row);
    }

    Json result = {{"kind", "cx.native-callable-signature/1"},
                   {"typeId", root},
                   {"graphTruncated", graph_truncated},
                   {"wrappers", Json::array()}, {"function", nullptr},
                   {"returnType", nullptr}, {"parameters", Json::array()},
                   {"parametersTruncated", false}, {"form", "undetermined"}};
    constexpr std::size_t max_wrappers = 32;
    constexpr std::size_t max_parameters = 256;
    std::set<Json> visited;
    Json current = root;
    const auto finish = [&](const char* status, const char* reason) {
        result["status"] = status;
        result["reason"] = reason;
        return result;
    };

    for (;;) {
        if (!visited.insert(current).second) {
            result["stoppedAt"] = current;
            return finish("cycle", "wrapper-cycle");
        }
        const auto found = nodes.find(current);
        if (found == nodes.end()) {
            result["stoppedAt"] = current;
            return finish(graph_truncated ? "limited" : "unresolved",
                          graph_truncated ? "type-record-outside-graph" : "type-record-unavailable");
        }
        const auto& row = *found->second;
        const auto kind = type_kind(row);
        if (kind == TypeKind::function) {
            result["form"] = result.at("wrappers").empty() ? "direct" : "wrapped";
            result["function"] = row;
            result["returnType"] = resolve(row.contains("element") ? &row.at("element") : nullptr, nodes, graph_truncated);
            bool incomplete = result.at("returnType").at("status") != "resolved";
            bool limited = result.at("returnType").at("status") == "limited";
            if (row.contains("parameters") && row.at("parameters").is_array()) {
                const auto& arguments = row.at("parameters");
                const auto count = std::min(arguments.size(), max_parameters);
                for (std::size_t i = 0; i < count; ++i) {
                    auto parameter = resolve(&arguments.at(i), nodes, graph_truncated);
                    if (parameter.at("status") != "resolved") incomplete = true;
                    if (parameter.at("status") == "limited") limited = true;
                    parameter["index"] = i;
                    parameter["reference"] = arguments.at(i);
                    result["parameters"].push_back(std::move(parameter));
                }
                if (arguments.size() > count) result["parametersTruncated"] = true;
            } else {
                incomplete = true;
            }
            if (result.at("parametersTruncated") == true)
                return finish("limited", "parameter-limit");
            if (limited) return finish("limited", "function-types-outside-graph");
            if (incomplete) return finish("unresolved", "incomplete-function-types");
            return finish("available", "function-record-resolved");
        }
        if (kind == TypeKind::other) {
            result["stoppedAt"] = current;
            result["terminalRecord"] = row;
            return finish("unsupported", "non-function-type");
        }
        if (result.at("wrappers").size() >= max_wrappers) {
            result["stoppedAt"] = current;
            return finish("limited", "wrapper-depth-limit");
        }
        // Keep the complete wrapper record, including its ID, owner and qualifiers.
        result["wrappers"].push_back(row);
        const Json* next = row.contains("element") ? reference(row.at("element")) : nullptr;
        if (!next) {
            result["stoppedAt"] = current;
            return finish("unresolved", "missing-wrapper-element");
        }
        current = *next;
    }
}

} // namespace cx::analyzer
