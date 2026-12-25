// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_schema_refs.hpp>
#include <algorithm>

#include <map>
#include <optional>
#include <set>
#include <utility>

namespace cx::api {
namespace {
using cx::json::array;
using cx::json::object;
using cx::json::value;
using code = OpenApiSchemaRefsErrorCode;

OpenApiSchemaRefsError error(code c, std::string reference, std::string detail) {
    return {c, std::move(reference), std::move(detail)};
}

std::string escape_token(std::string_view token) {
    std::string escaped;
    for (char c : token) {
        if (c == '~') escaped += "~0";
        else if (c == '/') escaped += "~1";
        else escaped.push_back(c);
    }
    return escaped;
}

// Bound both nesting and total work, including repeated reference expansion.
struct traversal_budget {
    static constexpr std::size_t max_depth = 128;
    static constexpr std::size_t max_nodes = 1000000;
    std::size_t remaining = max_nodes;

    std::expected<void, OpenApiSchemaRefsError> visit(std::size_t depth,
                                                      const std::string& location) {
        if (depth > max_depth || remaining == 0)
            return std::unexpected(error(code::invalid_schema, location,
                                         "schema reference traversal budget exceeded"));
        --remaining;
        return {};
    }
};

struct resolver {
    const object& components;
    traversal_budget& budget;
    std::set<std::string> active;

    std::expected<value, OpenApiSchemaRefsError> resolve_name(
        const std::string& name, const std::string& reference, std::size_t depth) {
        auto it = components.find(name);
        if (it == components.end())
            return std::unexpected(error(code::missing_schema, reference,
                                         "referenced component schema does not exist"));
        if (!active.insert(name).second)
            return std::unexpected(error(code::reference_cycle, reference,
                                         "component schema reference cycle detected"));
        auto result = resolve_value(it->second, "#/components/schemas/" + escape_token(name), depth);
        active.erase(name);
        return result;
    }

    std::expected<value, OpenApiSchemaRefsError> resolve_value(
        const value& node, const std::string& location, std::size_t depth) {
        auto visit = budget.visit(depth, location);
        if (!visit) return std::unexpected(visit.error());
        if (node.is<object>()) {
            const auto& fields = node.as<object>();
            if (auto it = fields.find("$ref"); it != fields.end()) {
                if (!it->second.is<std::string>())
                    return std::unexpected(error(code::malformed_reference, location, "$ref must be a string"));
                const auto& ref = it->second.as<std::string>();
                auto name = openapi_schema_ref_name(ref);
                if (!name) return std::unexpected(name.error());
                // Substitution is not a general JSON Schema evaluator:
                // never silently discard sibling assertions or annotations.
                if (fields.size() != 1)
                    return std::unexpected(error(code::invalid_schema, location,
                        "schema projection does not support $ref siblings"));
                return resolve_name(*name, ref, depth + 1);
            }
            object result;
            for (const auto& [key, child] : fields) {
                auto projected = resolve_value(child, location + "/" + escape_token(key), depth + 1);
                if (!projected) return std::unexpected(projected.error());
                result.emplace(key, std::move(*projected));
            }
            return value(std::move(result));
        }
        if (node.is<array>()) {
            array result;
            const auto& items = node.as<array>();
            for (std::size_t i = 0; i < items.size(); ++i) {
                auto projected = resolve_value(items[i], location + "/" + std::to_string(i), depth + 1);
                if (!projected) return std::unexpected(projected.error());
                result.push_back(std::move(*projected));
            }
            return value(std::move(result));
        }
        return node;
    }
};

std::expected<void, OpenApiSchemaRefsError> collect_references(
    const value& node, const std::string& location,
    std::map<std::string, std::vector<std::string>>& usages,
    traversal_budget& budget, std::size_t depth) {
    auto visit = budget.visit(depth, location);
    if (!visit) return visit;
    if (node.is<object>()) {
        const auto& fields = node.as<object>();
        if (auto it = fields.find("$ref"); it != fields.end()) {
            if (!it->second.is<std::string>())
                return std::unexpected(error(code::malformed_reference, location, "$ref must be a string"));
            auto name = openapi_schema_ref_name(it->second.as<std::string>());
            if (!name) return std::unexpected(name.error());
            usages[*name].push_back(location + "/$ref");
        }
        for (const auto& [key, child] : fields) {
            auto result = collect_references(child, location + "/" + escape_token(key), usages, budget, depth + 1);
            if (!result) return result;
        }
    } else if (node.is<array>()) {
        const auto& items = node.as<array>();
        for (std::size_t i = 0; i < items.size(); ++i) {
            auto result = collect_references(items[i], location + "/" + std::to_string(i), usages, budget, depth + 1);
            if (!result) return result;
        }
    }
    return {};
}
} // namespace

std::expected<std::string, OpenApiSchemaRefsError>
openapi_schema_ref_name(std::string_view reference) {
    constexpr std::string_view prefix = "#/components/schemas/";
    if (!reference.starts_with(prefix) || reference.size() == prefix.size())
        return std::unexpected(error(code::malformed_reference, std::string(reference),
                                     "only #/components/schemas/<name> references are supported"));
    const auto encoded_token = reference.substr(prefix.size());
    auto malformed = [&](std::string detail) {
        return std::unexpected(error(code::malformed_reference, std::string(reference),
                                     std::move(detail)));
    };
    if (encoded_token.find('#') != std::string_view::npos)
        return malformed("schema reference has an unescaped fragment delimiter");
    auto hex = [](char c) noexcept -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string token;
    token.reserve(encoded_token.size());
    for (std::size_t i = 0; i < encoded_token.size(); ++i) {
        if (encoded_token[i] != '%') {
            token.push_back(encoded_token[i]);
            continue;
        }
        if (encoded_token.size() - i < 3)
            return malformed("invalid URI fragment percent escape");
        int high = hex(encoded_token[i + 1]), low = hex(encoded_token[i + 2]);
        if (high < 0 || low < 0)
            return malformed("invalid URI fragment percent escape");
        token.push_back(static_cast<char>(high * 16 + low));
        i += 2;
    }
    // URI percent decoding precedes JSON Pointer token decoding.
    if (token.find('/') != std::string::npos)
        return malformed("schema reference must contain exactly one JSON Pointer token");
    std::string decoded;
    decoded.reserve(token.size());
    for (std::size_t i = 0; i < token.size(); ++i) {
        if (token[i] != '~') {
            decoded.push_back(token[i]);
            continue;
        }
        if (i + 1 >= token.size() || (token[i + 1] != '0' && token[i + 1] != '1'))
            return std::unexpected(error(code::malformed_reference, std::string(reference),
                                         "JSON Pointer contains an invalid escape"));
        decoded.push_back(token[++i] == '0' ? '~' : '/');
    }
    return decoded;
}

std::expected<OpenApiSchemaRefsReport, OpenApiSchemaRefsError>
openapi_schema_refs(const value& document) {
    if (!document.is<object>())
        return std::unexpected(error(code::invalid_document, {}, "OpenAPI document must be a JSON object"));
    const auto& root = document.as<object>();
    auto components = root.find("components");
    if (components == root.end() || !components->second.is<object>())
        return std::unexpected(error(code::invalid_components, {}, "components must be an object"));
    const auto& fields = components->second.as<object>();
    auto schemas = fields.find("schemas");
    if (schemas == fields.end() || !schemas->second.is<object>())
        return std::unexpected(error(code::invalid_components, {}, "components.schemas must be an object"));
    const auto& definitions = schemas->second.as<object>();
    for (const auto& [name, schema] : definitions) {
        if (!schema.is<object>() && !schema.is<bool>())
            return std::unexpected(error(code::invalid_schema, "#/components/schemas/" + escape_token(name),
                                         "component schema must be an object or boolean"));
    }
    OpenApiSchemaRefsReport report;
    traversal_budget scan_budget;
    auto collected = collect_references(document, "#", report.usages, scan_budget, 0);
    if (!collected) return std::unexpected(collected.error());
    for (auto& [name, locations] : report.usages) {
        (void)name;
        std::sort(locations.begin(), locations.end());
    }
    traversal_budget projection_budget;
    resolver project{definitions, projection_budget, {}};
    for (const auto& [name, locations] : report.usages) {
        (void)locations;
        if (!definitions.contains(name))
            return std::unexpected(error(code::missing_schema, "#/components/schemas/" + escape_token(name),
                                         "referenced component schema does not exist"));
    }
    for (const auto& [name, schema] : definitions) {
        (void)schema;
        const auto ref = "#/components/schemas/" + escape_token(name);
        auto projected = project.resolve_name(name, ref, 0);
        if (!projected) return std::unexpected(projected.error());
        report.schemas.emplace(name, std::move(*projected));
    }
    return report;
}
} // namespace cx::api
