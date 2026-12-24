// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_components.hpp>

#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {
using cx::json::array;
using cx::json::object;
using cx::json::value;

bool kind(const value& v, char c) {
    switch (c) {
    case '{': return v.is<object>();
    case '[': return v.is<array>();
    case '"': return v.is<std::string>();
    case 't': return v.is<bool>() && v.as<bool>();
    case 'f': return v.is<bool>() && !v.as<bool>();
    default: return false;
    }
}

bool valid_name(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decode the URI fragment before decoding JSON Pointer tokens.
std::vector<std::string> pointer_tokens(std::string_view ref, const std::string& name) {
    auto fail = [&]() -> void {
        throw OpenApiComponentsError{name, "Malformed local reference: " + std::string(ref)};
    };
    if (ref.empty() || ref.front() != '#') fail();
    std::string decoded;
    for (std::size_t i = 1; i < ref.size(); ++i) {
        if (ref[i] == '%') {
            if (i + 2 >= ref.size()) fail();
            int a = hex_digit(ref[i + 1]), b = hex_digit(ref[i + 2]);
            if (a < 0 || b < 0) fail();
            decoded.push_back(static_cast<char>(a * 16 + b));
            i += 2;
        } else decoded.push_back(ref[i]);
    }
    if (decoded.empty()) return {};
    if (decoded.front() != '/') fail();
    std::vector<std::string> tokens;
    std::string token;
    for (std::size_t i = 1; i < decoded.size(); ++i) {
        char c = decoded[i];
        if (c == '/') {
            tokens.push_back(std::move(token));
            token.clear();
        } else if (c == '~') {
            if (++i >= decoded.size() || (decoded[i] != '0' && decoded[i] != '1')) fail();
            token.push_back(decoded[i] == '0' ? '~' : '/');
        } else token.push_back(c);
    }
    tokens.push_back(std::move(token));
    return tokens;
}

std::string derived_name(const std::string& root, const std::vector<std::string>& tokens) {
    // Encode the token sequence injectively, including empty tokens.
    constexpr char hex[] = "0123456789abcdef";
    std::string result = root + "__";
    for (const auto& token : tokens) {
        result += '_';
        for (unsigned char c : token) {
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

value target_at(value current, const std::vector<std::string>& tokens,
                const std::string& root, const std::string& ref) {
    for (const auto& token : tokens) {
        if (kind(current, '{')) {
            auto& obj = current.as<object>();
            auto it = obj.find(token);
            if (it == obj.end())
                throw OpenApiComponentsError{root, "Unresolved reference: " + ref};
            value next = it->second;
            current = std::move(next);
        } else if (kind(current, '[')) {
            std::size_t index = 0;
            auto [end, ec] = std::from_chars(token.data(), token.data() + token.size(), index);
            auto& arr = current.as<array>();
            if (token.empty() || (token.size() > 1 && token.front() == '0') ||
                ec != std::errc{} || end != token.data() + token.size() || index >= arr.size())
                throw OpenApiComponentsError{root, "Invalid array reference: " + ref};
            value next = arr.at(index);
            current = std::move(next);
        } else throw OpenApiComponentsError{root, "Unresolved reference: " + ref};
    }
    return current;
}

struct assembler {
    std::map<std::string, value> explicit_schemas;
    object output;
    std::map<std::string, std::string> owners;

    void reserve_name(const std::string& name, const std::string& owner) {
        auto [it, fresh] = owners.emplace(name, owner);
        if (!fresh && it->second != owner)
            throw OpenApiComponentsError{name, "Generated component name conflicts with another component"};
    }

    void rewrite(value& node, const std::string& root, const value& source) {
        if (!kind(node, '{')) return;
        auto& obj = node.as<object>();
        auto ref_it = obj.find("$ref");
        if (ref_it != obj.end()) {
            if (!kind(ref_it->second, '"'))
                throw OpenApiComponentsError{root, "$ref must be a string"};
            const auto ref = ref_it->second.as<std::string>();
            if (!ref.empty() && ref.front() == '#') {
                const auto tokens = pointer_tokens(ref, root);
                std::string name;
                if (tokens.size() == 3 && tokens[0] == "components" && tokens[1] == "schemas") {
                    name = tokens[2];
                    if (!explicit_schemas.contains(name))
                        throw OpenApiComponentsError{root, "Unknown component reference: " + ref};
                } else if (tokens.empty()) name = root;
                else {
                    name = derived_name(root, tokens);
                    // Reserve before descending so recursive schemas terminate.
                    const bool fresh = !owners.contains(name);
                    reserve_name(name, "local:" + root + ":" + name);
                    if (fresh) {
                        value target = target_at(source, tokens, root, ref);
                        if (!kind(target, '{') && !kind(target, 't') && !kind(target, 'f'))
                            throw OpenApiComponentsError{root, "Reference target is not a schema: " + ref};
                        rewrite(target, root, source);
                        output.emplace(name, std::move(target));
                    }
                }
                // openapi_document rebases #/ references under components/schemas.
                ref_it->second = "#/" + name;
            }
        }

        // Visit schema-valued keywords only. Defaults, examples and enum values
        // can contain literal $ref keys and must remain untouched.
        for (const char* key : {"properties", "patternProperties", "$defs", "definitions", "dependentSchemas"}) {
            auto it = obj.find(key);
            if (it != obj.end() && kind(it->second, '{')) {
                for (auto& [name, child] : it->second.as<object>()) {
                    (void)name;
                    rewrite(child, root, source);
                }
            }
        }
        for (const char* key : {"allOf", "anyOf", "oneOf", "prefixItems"}) {
            auto it = obj.find(key);
            if (it != obj.end() && kind(it->second, '['))
                for (auto& child : it->second.as<array>()) rewrite(child, root, source);
        }
        for (const char* key : {"items", "additionalProperties", "unevaluatedProperties", "contains",
                                "not", "if", "then", "else", "propertyNames", "additionalItems",
                                "unevaluatedItems", "contentSchema"}) {
            auto it = obj.find(key);
            if (it != obj.end()) rewrite(it->second, root, source);
        }
    }
};
} // namespace

std::expected<value, OpenApiComponentsError>
openapi_components(std::span<const OpenApiComponentSchema> schemas) {
    try {
        assembler a;
        for (const auto& entry : schemas) {
            if (!valid_name(entry.name))
                throw OpenApiComponentsError{entry.name, "Invalid OpenAPI component name"};
            if (!kind(entry.schema, '{') && !kind(entry.schema, 't') && !kind(entry.schema, 'f'))
                throw OpenApiComponentsError{entry.name, "Schema must be an object or boolean"};
            auto [it, fresh] = a.explicit_schemas.emplace(entry.name, entry.schema);
            if (!fresh && cx::json::stringify(it->second) != cx::json::stringify(entry.schema))
                throw OpenApiComponentsError{entry.name, "Conflicting schemas with the same name"};
            a.reserve_name(entry.name, "explicit:" + entry.name);
        }
        for (const auto& [name, source] : a.explicit_schemas) {
            value result = source;
            a.rewrite(result, name, source);
            a.output.emplace(name, std::move(result));
        }
        return value(std::move(a.output));
    } catch (const OpenApiComponentsError& error) {
        return std::unexpected(error);
    }
}

std::expected<value, OpenApiComponentsError>
openapi_document_with_components(std::span<const RouteSpec> routes, OpenApiInfo info,
                                 std::span<const OpenApiComponentSchema> schemas) {
    auto components = openapi_components(schemas);
    if (!components) return std::unexpected(components.error());
    return openapi_document(routes, std::move(info), std::move(*components));
}

std::expected<value, OpenApiComponentsError>
openapi_document_with_components(const App& app, OpenApiInfo info,
                                 std::span<const OpenApiComponentSchema> schemas) {
    auto components = openapi_components(schemas);
    if (!components) return std::unexpected(components.error());
    return openapi_document(app, std::move(info), std::move(*components));
}
} // namespace cx::api
