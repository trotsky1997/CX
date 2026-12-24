// SPDX-License-Identifier: Apache-2.0
#include "capnp_specialize.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

bool upper(char c) { return c >= 'A' && c <= 'Z'; }
bool lower(char c) { return c >= 'a' && c <= 'z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

bool type_name(std::string_view s) {
    if (s.empty() || !upper(s.front())) return false;
    return std::all_of(s.begin()+1, s.end(), [](char c) {
        return upper(c) || lower(c) || digit(c) || c == '_';
    });
}

bool builtin(std::string_view s) {
    constexpr std::array<std::string_view, 15> names={
        "Void", "Bool", "Int8", "Int16", "Int32", "Int64", "UInt8",
        "UInt16", "UInt32", "UInt64", "Float32", "Float64", "Text", "Data", "List"
    };
    return std::find(names.begin(), names.end(), s) != names.end();
}

struct Context {
    const Document& document;
    const Declaration& source;
    const Specialization& request;
    SpecializationOptions options;
    std::unordered_map<std::string, const Declaration*> declarations;
    std::unordered_map<std::string, std::size_t> parameters;
    std::unordered_set<std::string> imports;
    std::size_t nodes=0;

    std::expected<void, Error> count(std::size_t depth, Location loc) {
        if (depth > options.max_type_depth)
            return std::unexpected(Error{loc, "specialization type depth limit exceeded"});
        if (nodes >= options.max_type_nodes)
            return std::unexpected(Error{loc, "specialization type node limit exceeded"});
        ++nodes;
        return {};
    }

    // Validate a concrete type and copy it. This also bounds expansion when a
    // parameter is used repeatedly or below several List constructors.
    std::expected<Type, Error> concrete(const Type& t, Location loc, std::size_t depth) {
        auto counted=count(depth, loc);
        if (!counted) return std::unexpected(counted.error());
        if (!type_name(t.name) || imports.contains(t.name))
            return std::unexpected(Error{loc, "qualified or imported type is unsupported: " + t.name});
        if (t.name == "List") {
            if (t.arguments.size() != 1)
                return std::unexpected(Error{loc, "List requires exactly one type argument"});
            auto element=concrete(t.arguments.front(), loc, depth+1);
            if (!element) return std::unexpected(element.error());
            return Type{"List", {std::move(*element)}};
        }
        if (parameters.contains(t.name))
            return std::unexpected(Error{loc, "unresolved generic parameter: " + t.name});
        if (!t.arguments.empty())
            return std::unexpected(Error{loc, "unsupported generic application: " + t.name});
        if (builtin(t.name)) return Type{t.name, {}};
        auto it=declarations.find(t.name);
        if (it == declarations.end())
            return std::unexpected(Error{loc, "unknown local type: " + t.name});
        if (it->second == &source || !it->second->generic_parameters.empty())
            return std::unexpected(Error{loc, "recursive or unresolved generic type: " + t.name});
        return Type{t.name, {}};
    }

    std::expected<Type, Error> substitute(const Type& t, Location loc, std::size_t depth) {
        auto param=parameters.find(t.name);
        if (param != parameters.end()) {
            if (!t.arguments.empty())
                return std::unexpected(Error{loc, "generic parameter cannot take arguments: " + t.name});
            return concrete(request.arguments[param->second], loc, depth);
        }
        if (t.name == "List") {
            auto counted=count(depth, loc);
            if (!counted) return std::unexpected(counted.error());
            if (t.arguments.size() != 1)
                return std::unexpected(Error{loc, "List requires exactly one type argument"});
            auto element=substitute(t.arguments.front(), loc, depth+1);
            if (!element) return std::unexpected(element.error());
            return Type{"List", {std::move(*element)}};
        }
        return concrete(t, loc, depth);
    }
};

} // namespace

std::expected<Declaration, Error> specialize(
    const Document& document, const Specialization& request, SpecializationOptions options) {
    Location loc{};
    if (!type_name(request.generic_name) || !type_name(request.name) || builtin(request.name))
        return std::unexpected(Error{loc, "expected simple struct names for source and derivative"});

    const Declaration* source=nullptr;
    for (const auto& d : document.declarations) {
        if (d.name != request.generic_name) continue;
        if (source) return std::unexpected(Error{d.location, "ambiguous source declaration: " + d.name});
        source=&d;
    }
    if (!source) return std::unexpected(Error{loc, "source declaration not found: " + request.generic_name});
    loc=source->location;
    if (source->kind != Kind::structure || source->generic_parameters.empty())
        return std::unexpected(Error{loc, "source must be a generic struct"});
    if (!source->nested.empty())
        return std::unexpected(Error{loc, "nested declarations in a generic struct are unsupported"});
    if (request.arguments.size() != source->generic_parameters.size())
        return std::unexpected(Error{loc, "wrong number of specialization arguments"});

    Context ctx{document, *source, request, options, {}, {}, {}, 0};
    for (const auto& d : document.declarations) {
        if (d.name == request.name)
            return std::unexpected(Error{d.location, "derivative name already exists: " + d.name});
        if (request.id && d.id == request.id)
            return std::unexpected(Error{d.location, "derivative ID already exists: " + d.name});
        if (!ctx.declarations.emplace(d.name, &d).second)
            return std::unexpected(Error{d.location, "ambiguous local declaration: " + d.name});
    }
    for (const auto& i : document.imports) {
        ctx.imports.insert(i.alias);
        if (i.alias == request.name)
            return std::unexpected(Error{i.location, "derivative name conflicts with import: " + i.alias});
    }
    for (const auto& p : document.annotation_declarations) {
        if (request.id && p.id == *request.id)
            return std::unexpected(Error{p.location, "derivative ID conflicts with annotation: " + p.name});
        if (p.name == request.name)
            return std::unexpected(Error{p.location, "derivative name conflicts with annotation: " + p.name});
    }
    for (std::size_t i=0; i<source->generic_parameters.size(); ++i) {
        const auto& p=source->generic_parameters[i];
        if (!type_name(p) || builtin(p) || ctx.declarations.contains(p) || ctx.imports.contains(p)
            || !ctx.parameters.emplace(p, i).second)
            return std::unexpected(Error{loc, "invalid or ambiguous generic parameter: " + p});
    }
    // Check every supplied argument, including unused parameters.
    for (const auto& arg : request.arguments) {
        auto checked=ctx.concrete(arg, loc, 1);
        if (!checked) return std::unexpected(checked.error());
    }

    Declaration result=*source;
    result.name=request.name;
    result.id=request.id;
    result.generic_parameters.clear();
    for (auto& field : result.fields) {
        auto type=ctx.substitute(field.type, field.location, 1);
        if (!type) return std::unexpected(type.error());
        field.type=std::move(*type);
    }
    return result;
}

} // namespace cx::model::capnp::schema
