// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_docs.hpp"

#include <algorithm>
#include <map>
#include <string_view>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

constexpr char hex_digits[] = "0123456789abcdef";

std::string anchor(std::string_view name) {
    std::string result = "schema-";
    for (unsigned char c : name) {
        result += hex_digits[c >> 4];
        result += hex_digits[c & 15];
    }
    return result;
}

std::string escape(std::string_view value) {
    std::string result;
    for (unsigned char c : value) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        case '\'': result += "&#39;"; break;
        default:
            if (c < 32 || c == 127 || c == '|' || c == '`' || c == '\\' ||
                c == '*' || c == '_' || c == '[' || c == ']' || c == '#' ||
                c == '~') {
                result += "&#" + std::to_string(c) + ";";
            } else {
                result += static_cast<char>(c);
            }
        }
    }
    return result;
}

std::string code(std::string_view value) {
    return "<code>" + escape(value) + "</code>";
}

std::string location_text(Location location) {
    return "Line " + std::to_string(location.line) + ", column " +
           std::to_string(location.column);
}

std::string id_text(std::uint64_t id) {
    std::string result = "0x";
    for (int shift = 60; shift >= 0; shift -= 4)
        result += hex_digits[(id >> shift) & 15];
    return result;
}

template<class T>
std::string source_type(const T& type) {
    std::string result = type.name;
    if (!type.arguments.empty()) {
        result += '(';
        for (std::size_t i = 0; i < type.arguments.size(); ++i) {
            if (i) result += ", ";
            result += source_type(type.arguments[i]);
        }
        result += ')';
    }
    return result;
}

std::string resolved_type(const ResolvedType& type) {
    const char* name = nullptr;
    switch (type.kind) {
    case WireType::void_: name = "Void"; break;
    case WireType::boolean: name = "Bool"; break;
    case WireType::int8: name = "Int8"; break;
    case WireType::int16: name = "Int16"; break;
    case WireType::int32: name = "Int32"; break;
    case WireType::int64: name = "Int64"; break;
    case WireType::uint8: name = "UInt8"; break;
    case WireType::uint16: name = "UInt16"; break;
    case WireType::uint32: name = "UInt32"; break;
    case WireType::uint64: name = "UInt64"; break;
    case WireType::float32: name = "Float32"; break;
    case WireType::float64: name = "Float64"; break;
    case WireType::text: name = "Text"; break;
    case WireType::data: name = "Data"; break;
    case WireType::list: name = "List"; break;
    case WireType::structure:
    case WireType::enumeration: break;
    default: break;
    }
    std::string result = name ? name : type.declaration;
    if (!type.arguments.empty()) {
        result += '(';
        for (std::size_t i = 0; i < type.arguments.size(); ++i) {
            if (i) result += ", ";
            result += resolved_type(type.arguments[i]);
        }
        result += ')';
    }
    return result;
}

std::string type_cell(const Field& field, const FieldLayout& layout) {
    auto result = source_type(field.type);
    auto resolved = resolved_type(layout.type);
    if ((layout.type.kind == WireType::structure ||
         layout.type.kind == WireType::enumeration) && result != resolved &&
        !resolved.empty())
        return code(result) + " (" + code(resolved) + ")";
    return code(result);
}

void heading(std::string& out, const std::string& name, std::string_view kind,
             std::optional<std::uint64_t> id, Location location) {
    out += "<a id=\"" + anchor(name) + "\"></a>\n\n## " + escape(name) + "\n\n";
    out += std::string(kind) + " · " + location_text(location);
    if (id) out += " · " + code(id_text(*id));
    out += "\n\n";
}

std::string parameter_list(const std::vector<interface_model::Parameter>& parameters) {
    std::string result = "(";
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        if (i) result += ", ";
        result += parameters[i].name + " :" + source_type(parameters[i].type);
    }
    return result + ")";
}

std::string method_signature(const interface_model::Method& method) {
    return method.name + " @" + std::to_string(method.ordinal) + " " +
           parameter_list(method.parameters) + " -> " + parameter_list(method.results);
}

struct Renderer {
    std::map<std::string, const StructureLayout*> structures;
    std::map<std::string, const EnumerationLayout*> enumerations;
    std::map<std::string, bool> seen;
    std::string out;

    std::expected<void, Error> declaration(const Declaration& decl,
                                           const std::string& prefix) {
        const auto name = prefix.empty() ? decl.name : prefix + "." + decl.name;
        if (!seen.emplace(name, true).second)
            return std::unexpected(Error{decl.location, "Duplicate declaration: " + name});
        if (decl.kind == Kind::structure) {
            auto it = structures.find(name);
            if (it == structures.end() || enumerations.contains(name))
                return std::unexpected(Error{decl.location, "Missing or conflicting structure layout: " + name});
            const auto& layout = *it->second;
            if (layout.id != decl.id)
                return std::unexpected(Error{decl.location, "Structure ID mismatch: " + name});
            heading(out, name, "Struct", decl.id, decl.location);
            if (!decl.generic_parameters.empty()) {
                out += "Type parameters: ";
                for (std::size_t i = 0; i < decl.generic_parameters.size(); ++i) {
                    if (i) out += ", ";
                    out += code(decl.generic_parameters[i]);
                }
                out += "\n\n";
            }
            if (layout.fields.size() != decl.fields.size())
                return std::unexpected(Error{decl.location, "Field count mismatch: " + name});
            if (!layout.fields.empty()) {
                out += "| Ordinal | Field | Type | Default | Union | Source |\n";
                out += "| --- | --- | --- | --- | --- | --- |\n";
                std::map<std::uint16_t, const Field*> fields;
                for (const auto& field : decl.fields)
                    if (!fields.emplace(field.ordinal, &field).second)
                        return std::unexpected(Error{field.location, "Duplicate field ordinal: " + name});
                std::optional<std::uint16_t> previous;
                for (const auto& field_layout : layout.fields) {
                    auto f = fields.find(field_layout.ordinal);
                    if (f == fields.end() || f->second->name != field_layout.name ||
                        (previous && field_layout.ordinal <= *previous))
                        return std::unexpected(Error{field_layout.location, "Field layout mismatch: " + name});
                    previous = field_layout.ordinal;
                    const auto& field = *f->second;
                    out += "| " + std::to_string(field.ordinal) + " | " + code(field.name) +
                           " | " + type_cell(field, field_layout) + " | ";
                    if (field.default_expression) out += code(*field.default_expression);
                    else out += "—";
                    out += field.union_member ? " | Yes | " : " | — | ";
                    out += location_text(field.location) + " |\n";
                }
                out += "\n";
            }
        } else if (decl.kind == Kind::enumeration) {
            if (!enumerations.contains(name) || structures.contains(name))
                return std::unexpected(Error{decl.location, "Missing or conflicting enumeration layout: " + name});
            heading(out, name, "Enum", decl.id, decl.location);
            if (!decl.enumerators.empty()) {
                out += "| Ordinal | Enumerant | Source |\n";
                out += "| --- | --- | --- |\n";
                auto enumerators = decl.enumerators;
                std::sort(enumerators.begin(), enumerators.end(),
                          [](const Enumerator& a, const Enumerator& b) { return a.ordinal < b.ordinal; });
                for (const auto& enumerator : enumerators) {
                    out += "| " + std::to_string(enumerator.ordinal) + " | " + code(enumerator.name) +
                           " | " + location_text(enumerator.location) + " |\n";
                }
                out += "\n";
            }
        } else if (decl.kind == Kind::interface_type) {
            if (structures.contains(name) || enumerations.contains(name))
                return std::unexpected(Error{decl.location, "Conflicting interface layout: " + name});
            heading(out, name, "Interface", decl.id, decl.location);
            if (!decl.interface_extends.empty()) {
                out += "Extends: ";
                for (std::size_t i = 0; i < decl.interface_extends.size(); ++i) {
                    if (i) out += ", ";
                    out += code(decl.interface_extends[i]);
                }
                out += "\n\n";
            }
            if (!decl.interface_methods.empty()) {
                out += "| Ordinal | Method | Signature | Source |\n";
                out += "| --- | --- | --- | --- |\n";
                auto methods = decl.interface_methods;
                std::sort(methods.begin(), methods.end(),
                          [](const auto& a, const auto& b) { return a.ordinal < b.ordinal; });
                for (const auto& method : methods) {
                    Location location{method.location.offset, method.location.line, method.location.column};
                    out += "| " + std::to_string(method.ordinal) + " | " + code(method.name) +
                           " | " + code(method_signature(method)) + " | " + location_text(location) + " |\n";
                }
                out += "\n";
            }
        }
        for (const auto& nested : decl.nested) {
            auto result = declaration(nested, name);
            if (!result) return result;
        }
        return {};
    }
};

} // namespace

std::expected<std::string, Error> generate_markdown(const Document& document,
                                                   const LayoutDocument& layout) {
    Renderer renderer;
    for (const auto& structure : layout.structures) {
        if (!renderer.structures.emplace(structure.name, &structure).second)
            return std::unexpected(Error{{}, "Duplicate structure layout: " + structure.name});
    }
    for (const auto& enumeration : layout.enumerations) {
        if (!renderer.enumerations.emplace(enumeration.name, &enumeration).second)
            return std::unexpected(Error{{}, "Duplicate enumeration layout: " + enumeration.name});
    }
    renderer.out = "# Cap'n Proto schema\n\nFile ID: " + code(id_text(document.file_id)) + "\n\n";
    for (const auto& decl : document.declarations) {
        auto result = renderer.declaration(decl, "");
        if (!result) return std::unexpected(result.error());
    }
    return std::move(renderer.out);
}

} // namespace cx::model::capnp::schema
