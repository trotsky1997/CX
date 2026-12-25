// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_emit.hpp"

#include <ostream>
#include <sstream>

namespace cx::model::capnp::schema {
namespace {

void type_out(std::ostream& o, const Type& t) {
    o << t.name;
    if (!t.arguments.empty()) {
        o << '(';
        for (std::size_t i = 0; i < t.arguments.size(); ++i) {
            if (i) o << ", ";
            type_out(o, t.arguments[i]);
        }
        o << ')';
    }
}

void interface_type_out(std::ostream& o, const interface_model::Type& t) {
    o << t.name;
    if (!t.arguments.empty()) {
        o << '(';
        for (std::size_t i = 0; i < t.arguments.size(); ++i) {
            if (i) o << ", ";
            interface_type_out(o, t.arguments[i]);
        }
        o << ')';
    }
}

void apps_out(std::ostream& o, const std::vector<AnnotationApplication>& apps) {
    for (const auto& app : apps) {
        o << " $" << app.name;
        if (app.expression) o << '(' << *app.expression << ')';
    }
}

void id_out(std::ostream& o, std::uint64_t id) {
    const auto flags = o.flags();
    o << " @0x" << std::hex << id;
    o.flags(flags);
}

void field_out(std::ostream& o, const Field& field, const std::string& pad) {
    o << pad << field.name << " @" << field.ordinal << " :";
    type_out(o, field.type);
    if (field.default_expression) o << " = " << *field.default_expression;
    apps_out(o, field.annotations);
    o << ";\n";
}

void parameters_out(std::ostream& o, const std::vector<interface_model::Parameter>& parameters) {
    o << '(';
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        if (i) o << ", ";
        o << parameters[i].name << " :";
        interface_type_out(o, parameters[i].type);
    }
    o << ')';
}

void decl_out(std::ostream& o, const Declaration& d, unsigned n) {
    const std::string pad(n, ' ');
    const char* keyword = "struct ";
    switch (d.kind) {
    case Kind::structure: break;
    case Kind::enumeration: keyword = "enum "; break;
    case Kind::interface_type: keyword = "interface "; break;
    }
    o << pad << keyword << d.name;
    if (d.kind != Kind::enumeration && !d.generic_parameters.empty()) {
        o << '(';
        for (std::size_t i = 0; i < d.generic_parameters.size(); ++i) {
            if (i) o << ", ";
            o << d.generic_parameters[i];
        }
        o << ')';
    }
    if (d.id) id_out(o, *d.id);
    if (d.kind == Kind::interface_type && !d.interface_extends.empty()) {
        o << " extends(";
        for (std::size_t i = 0; i < d.interface_extends.size(); ++i) {
            if (i) o << ", ";
            o << d.interface_extends[i];
        }
        o << ')';
    }
    apps_out(o, d.annotations);
    o << " {\n";
    if (d.kind == Kind::structure) {
        bool union_emitted = false;
        for (const auto& field : d.fields) {
            if (!field.union_member) {
                field_out(o, field, pad + "  ");
            } else if (!union_emitted) {
                union_emitted = true;
                o << pad << "  union {\n";
                for (const auto& arm : d.fields) {
                    if (arm.union_member) field_out(o, arm, pad + "    ");
                }
                o << pad << "  }\n";
            }
        }
    } else if (d.kind == Kind::enumeration) {
        for (const auto& e : d.enumerators) {
            o << pad << "  " << e.name << " @" << e.ordinal;
            apps_out(o, e.annotations);
            o << ";\n";
        }
    } else if (d.kind == Kind::interface_type) {
        for (const auto& method : d.interface_methods) {
            o << pad << "  " << method.name << " @" << method.ordinal << ' ';
            parameters_out(o, method.parameters);
            o << " -> ";
            parameters_out(o, method.results);
            o << ";\n";
        }
    }
    for (const auto& nested : d.nested) decl_out(o, nested, n + 2);
    o << pad << "}\n";
}

} // namespace

std::expected<std::string, Error> emit(const Document& d) {
    if (!d.file_id) return std::unexpected(Error{{}, "file ID must be nonzero"});
    std::ostringstream o;
    o << "@0x" << std::hex << d.file_id << std::dec << ";\n";
    for (const auto& x : d.imports) o << "using " << x.alias << " = import \"" << x.path << "\";\n";
    for (const auto& a : d.annotation_declarations) {
        if (a.name.empty() || a.targets.empty())
            return std::unexpected(Error{a.location, "invalid annotation declaration"});
        o << "annotation " << a.name;
        id_out(o, a.id);
        o << " (";
        for (std::size_t i = 0; i < a.targets.size(); ++i) {
            if (i) o << ", ";
            switch (a.targets[i]) {
            case AnnotationTarget::file: o << "file"; break;
            case AnnotationTarget::structure: o << "struct"; break;
            case AnnotationTarget::field: o << "field"; break;
            case AnnotationTarget::enumeration: o << "enum"; break;
            case AnnotationTarget::enumerator: o << "enumerant"; break;
            case AnnotationTarget::interface_type: o << "interface"; break;
            }
        }
        o << ") :";
        type_out(o, a.value_type);
        o << ";\n";
    }
    apps_out(o, d.annotations);
    if (!d.annotations.empty()) o << ";\n";
    for (const auto& x : d.declarations) decl_out(o, x, 0);
    return o.str();
}

} // namespace cx::model::capnp::schema
