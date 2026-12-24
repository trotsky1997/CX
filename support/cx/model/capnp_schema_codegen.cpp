#include "capnp_schema_codegen.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx::model::capnp::schema {
namespace {

bool is_identifier(std::string_view value) {
    if (value.empty()) return false;
    const auto first = static_cast<unsigned char>(value.front());
    if (!(std::isalpha(first) || value.front() == '_')) return false;
    for (char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (!(std::isalnum(c) || ch == '_')) return false;
    }
    static const std::set<std::string_view> keywords{
        "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char",
        "class", "const", "constexpr", "continue", "decltype", "default", "delete", "do", "double",
        "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto",
        "if", "inline", "int", "long", "namespace", "new", "noexcept", "nullptr", "operator", "or",
        "private", "protected", "public", "register", "reinterpret_cast", "return", "short", "signed",
        "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef",
        "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t",
        "while", "xor", "char8_t", "char16_t", "char32_t", "concept", "consteval", "constinit", "co_await",
        "co_return", "co_yield", "requires", "module", "import", "final", "override", "thread_local"
    };
    return !keywords.contains(value) && !(value.size() > 1 && value[0] == '_' && std::isupper(static_cast<unsigned char>(value[1])));
}

std::string cpp_type(const Type& type) {
    static const std::unordered_map<std::string, std::string> primitives{
        {"Bool", "bool"}, {"Int8", "std::int8_t"}, {"Int16", "std::int16_t"}, {"Int32", "std::int32_t"},
        {"Int64", "std::int64_t"}, {"UInt8", "std::uint8_t"}, {"UInt16", "std::uint16_t"},
        {"UInt32", "std::uint32_t"}, {"UInt64", "std::uint64_t"}, {"Float32", "float"},
        {"Float64", "double"}, {"Text", "std::string"}, {"Data", "std::vector<std::byte>"}, {"Void", "std::monostate"}
    };
    if (auto it = primitives.find(type.name); it != primitives.end()) return it->second;
    if (type.name == "List" && type.arguments.size() == 1) return "std::vector<" + cpp_type(type.arguments.front()) + ">";
    return {};
}

Error error(Location where, std::string message) { return Error{where, std::move(message)}; }

} // namespace

std::expected<std::string, Error> generate_cpp(const Document& document, std::string_view cpp_namespace) {
    if (cpp_namespace.empty()) return std::unexpected(error({}, "C++ namespace must not be empty"));
    std::vector<std::string> namespace_parts;
    for (std::size_t start = 0; start < cpp_namespace.size();) {
        const auto end = cpp_namespace.find("::", start);
        const auto part = cpp_namespace.substr(start, end == std::string_view::npos ? cpp_namespace.size() - start : end - start);
        if (!is_identifier(part)) return std::unexpected(error({}, "invalid or reserved C++ namespace component"));
        namespace_parts.emplace_back(part);
        if (end == std::string_view::npos) break;
        start = end + 2;
        if (start == cpp_namespace.size() || cpp_namespace.substr(start, 1) == ":") return std::unexpected(error({}, "invalid C++ namespace syntax"));
    }
    if (!document.imports.empty()) return std::unexpected(error(document.imports.front().location, "external imports are unsupported by standalone code generation"));

    std::set<std::string> names;
    for (const auto& declaration : document.declarations) {
        if (declaration.kind == Kind::interface_type) return std::unexpected(error(declaration.location, "Interface declarations require native interface code generation"));
        if (!declaration.generic_parameters.empty()) return std::unexpected(error(declaration.location,"Generic declarations require an explicit concrete specialization before generation"));
        if (!is_identifier(declaration.name)) return std::unexpected(error(declaration.location, "invalid or reserved declaration name"));
        if (!names.insert(declaration.name).second) return std::unexpected(error(declaration.location, "duplicate declaration name"));
        if (!declaration.nested.empty()) return std::unexpected(error(declaration.location, "nested or qualified declarations are unsupported"));
    }
    std::ostringstream out;
    out << "#pragma once\n#include <cstddef>\n#include <cstdint>\n#include <string>\n#include <variant>\n#include <vector>\n\n";
    for (const auto& part : namespace_parts) out << "namespace " << part << " {\n";
    out << "\nstruct SourceMetadata { std::uint64_t file_id; std::uint64_t type_id; const char* name; std::uint16_t ordinal; };\n";
    for (const auto& declaration : document.declarations) {
        if (declaration.kind == Kind::enumeration) {
            std::set<std::string> members;
            for (const auto& member : declaration.enumerators) {
                if (!is_identifier(member.name) || !members.insert(member.name).second) return std::unexpected(error(member.location, "invalid or duplicate enumerator name"));
            }
            out << "enum class " << declaration.name << " : std::uint16_t { ";
            for (std::size_t i = 0; i < declaration.enumerators.size(); ++i) { const auto& e = declaration.enumerators[i]; if (i) out << ", "; out << e.name << " = " << e.ordinal; }
            out << " };\n";
        } else {
            out << "struct " << declaration.name << " {\n";
            for (const auto& field : declaration.fields) {
                if (!is_identifier(field.name)) return std::unexpected(error(field.location, "invalid or reserved field name"));
                if (field.union_member) return std::unexpected(error(field.location, "anonymous union code generation is unsupported"));
                if (field.default_expression) return std::unexpected(error(field.location, "field defaults are unsupported by this generator"));
                std::string type = cpp_type(field.type);
                if (type.empty()) {
                    for (const auto& candidate : document.declarations) if (candidate.name == field.type.name && field.type.arguments.empty()) type = candidate.name;
                }
                if (type.empty()) return std::unexpected(error(field.location, "unsupported or unresolved field type: " + field.type.name));
                out << "    " << type << " " << field.name << "{};\n";
            }
            out << "};\n";
        }
        out << "inline constexpr SourceMetadata " << declaration.name << "_metadata{ " << document.file_id << "ULL, "
            << declaration.id.value_or(0) << "ULL, \"" << declaration.name << "\", 0 };\n";
        for (const auto& field : declaration.fields) out << "inline constexpr SourceMetadata " << declaration.name << "_" << field.name << "_metadata{ " << document.file_id << "ULL, " << declaration.id.value_or(0) << "ULL, \"" << declaration.name << "." << field.name << "\", " << field.ordinal << " };\n";
        for (const auto& member : declaration.enumerators) out << "inline constexpr SourceMetadata " << declaration.name << "_" << member.name << "_metadata{ " << document.file_id << "ULL, " << declaration.id.value_or(0) << "ULL, \"" << declaration.name << "." << member.name << "\", " << member.ordinal << " };\n";
    }
    for (auto it = namespace_parts.rbegin(); it != namespace_parts.rend(); ++it) out << "} // namespace " << *it << "\n";
    return out.str();
}

} // namespace cx::model::capnp::schema
