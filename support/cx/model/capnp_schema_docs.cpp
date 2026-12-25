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

// Source spelling for builtins is unambiguous; named references can require
// lexical resolution, which is outside this presentation-level check.
bool builtin_type_corresponds(const Type& source, const ResolvedType& resolved) {
    if (source.name == "List") {
        return resolved.kind == WireType::list && source.arguments.size() == 1 &&
               resolved.arguments.size() == 1 &&
               builtin_type_corresponds(source.arguments.front(), resolved.arguments.front());
    }
    constexpr std::pair<std::string_view, WireType> builtin[] = {
        {"Void", WireType::void_}, {"Bool", WireType::boolean},
        {"Int8", WireType::int8}, {"Int16", WireType::int16},
        {"Int32", WireType::int32}, {"Int64", WireType::int64},
        {"UInt8", WireType::uint8}, {"UInt16", WireType::uint16},
        {"UInt32", WireType::uint32}, {"UInt64", WireType::uint64},
        {"Float32", WireType::float32}, {"Float64", WireType::float64},
        {"Text", WireType::text}, {"Data", WireType::data}
    };
    for (auto [name, kind] : builtin)
        if (source.name == name)
            return resolved.kind == kind && source.arguments.empty() && resolved.arguments.empty();
    return true;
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

std::string_view target_name(AnnotationTarget target) {
    switch (target) {
    case AnnotationTarget::file: return "file";
    case AnnotationTarget::structure: return "struct";
    case AnnotationTarget::field: return "field";
    case AnnotationTarget::enumeration: return "enum";
    case AnnotationTarget::enumerator: return "enumerant";
    case AnnotationTarget::interface_type: return "interface";
    }
    return "unknown";
}

void annotation_applications(std::string& out, const std::string& label,
                             const std::vector<AnnotationApplication>& apps) {
    if (apps.empty()) return;
    out += label + ": ";
    for (std::size_t i = 0; i < apps.size(); ++i) {
        const auto& app = apps[i];
        if (i) out += "; ";
        std::string expression = "$" + app.name;
        if (app.expression) expression += "(" + *app.expression + ")";
        out += code(expression) + " (" + location_text(app.location) + ")";
    }
    out += "\n\n";
}

void annotation_declarations(std::string& out, const std::vector<AnnotationDeclaration>& declarations) {
    if (declarations.empty()) return;
    out += "## Annotation declarations\n\n";
    for (const auto& annotation : declarations) {
        std::string signature = annotation.name + " @" + id_text(annotation.id) + " (";
        for (std::size_t i = 0; i < annotation.targets.size(); ++i) {
            if (i) signature += ", ";
            signature += target_name(annotation.targets[i]);
        }
        signature += ") :" + source_type(annotation.value_type);
        out += "- " + code(signature) + " · " + location_text(annotation.location) + "\n";
    }
    out += "\n";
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
            annotation_applications(out, "Annotations", decl.annotations);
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
                    if (field.union_member != field_layout.discriminant.has_value())
                        return std::unexpected(Error{field.location, "Field union membership mismatch: " + name + "." + field.name});
                    if (!builtin_type_corresponds(field.type, field_layout.type))
                        return std::unexpected(Error{field.location, "Field builtin type mismatch: " + name + "." + field.name});
                    if (field.default_expression.has_value() != field_layout.default_value.explicit_value)
                        return std::unexpected(Error{field.location, "Field explicit default presence mismatch: " + name + "." + field.name});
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
            auto it = enumerations.find(name);
            if (it == enumerations.end() || structures.contains(name))
                return std::unexpected(Error{decl.location, "Missing or conflicting enumeration layout: " + name});
            const auto& layout = *it->second;
            if (layout.id != decl.id)
                return std::unexpected(Error{decl.location, "Enumeration ID mismatch: " + name});
            if (layout.enumerators.size() != decl.enumerators.size())
                return std::unexpected(Error{decl.location, "Enumerator count mismatch: " + name});
            heading(out, name, "Enum", decl.id, decl.location);
            annotation_applications(out, "Annotations", decl.annotations);
            if (!layout.enumerators.empty()) {
                out += "| Ordinal | Enumerant | Source |\n";
                out += "| --- | --- | --- |\n";
                std::map<std::uint16_t, const Enumerator*> source_members;
                for (const auto& member : decl.enumerators)
                    if (!source_members.emplace(member.ordinal, &member).second)
                        return std::unexpected(Error{member.location, "Duplicate enumerator ordinal: " + name});
                std::optional<std::uint16_t> previous;
                for (const auto& member : layout.enumerators) {
                    auto found = source_members.find(member.ordinal);
                    if (found == source_members.end() || found->second->name != member.name ||
                        (previous && member.ordinal <= *previous))
                        return std::unexpected(Error{member.location, "Enumerator layout mismatch: " + name});
                    previous = member.ordinal;
                    const auto& enumerator = *found->second;
                    out += "| " + std::to_string(enumerator.ordinal) + " | " + code(enumerator.name) +
                           " | " + location_text(enumerator.location) + " |\n";
                }
                out += "\n";
            }
        } else if (decl.kind == Kind::interface_type) {
            if (structures.contains(name) || enumerations.contains(name))
                return std::unexpected(Error{decl.location, "Conflicting interface layout: " + name});
            heading(out, name, "Interface", decl.id, decl.location);
            annotation_applications(out, "Annotations", decl.annotations);
            if (!decl.generic_parameters.empty()) {
                out += "Type parameters: ";
                for (std::size_t i = 0; i < decl.generic_parameters.size(); ++i) {
                    if (i) out += ", ";
                    out += code(decl.generic_parameters[i]);
                }
                out += "\n\n";
            }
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
        for (const auto& field : decl.fields)
            annotation_applications(out, "Field " + code(field.name) + " annotations", field.annotations);
        for (const auto& member : decl.enumerators)
            annotation_applications(out, "Enumerant " + code(member.name) + " annotations", member.annotations);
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
    if (document.file_id != layout.file_id)
        return std::unexpected(Error{document.file_id_location.value_or(Location{}), "Document and layout file ID mismatch"});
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
    annotation_applications(renderer.out, "File annotations", document.annotations);
    annotation_declarations(renderer.out, document.annotation_declarations);
    for (const auto& decl : document.declarations) {
        auto result = renderer.declaration(decl, "");
        if (!result) return std::unexpected(result.error());
    }
    for (const auto& [name, structure] : renderer.structures) {
        if (!renderer.seen.contains(name))
            return std::unexpected(Error{structure->location, "Unexpected structure layout: " + name});
    }
    for (const auto& [name, enumeration] : renderer.enumerations) {
        if (!renderer.seen.contains(name))
            return std::unexpected(Error{enumeration->location, "Unexpected enumeration layout: " + name});
    }
    return std::move(renderer.out);
}

} // namespace cx::model::capnp::schema
