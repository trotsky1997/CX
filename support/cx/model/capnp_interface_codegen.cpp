// SPDX-License-Identifier: Apache-2.0
#include "capnp_interface_codegen.hpp"
#include "capnp_bound_codegen.hpp"
#include "capnp_link_imports.hpp"
#include "capnp_schema_emit.hpp"

#include <cctype>
#include <limits>
#include <set>
#include <sstream>
#include <utility>

namespace cx::model::capnp::interface_codegen {
namespace {
using schema::Declaration;
using schema::Document;

schema::Location convert(InterfaceModel::Location location) {
    return {location.offset, location.line, location.column};
}
Error convert_error(const schema::Error& error) {
    return {{error.location.offset, error.location.line, error.location.column}, error.message};
}
schema::Type convert(const InterfaceModel::Type& type) {
    schema::Type result{type.name, {}};
    for (const auto& argument : type.arguments) result.arguments.push_back(convert(argument));
    return result;
}
std::string symbol(std::string_view name) {
    if (name.empty()) throw Error{{}, "Missing interface identifier"};
    std::string out;
    for (unsigned char c : name) {
        if (!std::isalnum(c) && c != '_') throw Error{{}, "Unsupported interface identifier"};
        out += static_cast<char>(c);
    }
    if (std::isdigit(static_cast<unsigned char>(out.front())))
        throw Error{{}, "Identifier starts with a digit"};
    return out;
}
Declaration parameters(std::string name, const std::vector<InterfaceModel::Parameter>& values,
                       InterfaceModel::Location location) {
    if (values.size() > std::numeric_limits<std::uint16_t>::max())
        throw Error{location, "Too many method parameters"};
    Declaration result;
    result.kind = schema::Kind::structure;
    result.name = std::move(name);
    result.location = convert(location);
    for (std::size_t index = 0; index < values.size(); ++index) {
        const auto& value = values[index];
        result.fields.push_back({value.name, static_cast<std::uint16_t>(index),
                                 convert(value.type), std::nullopt, false, convert(value.location)});
    }
    return result;
}

std::expected<std::string, Error> generate_impl(
    const InterfaceModel::Document& input, const std::string& root_identity,
    const schema::ImportSourceLoader* loader, Options options) {
    try {
        if (!input.declaration.extends.empty())
            return std::unexpected(Error{input.declaration.location, "Interface inheritance is unresolved"});
        if (!input.imports.empty() && (!loader || !*loader))
            return std::unexpected(Error{input.imports.front().location,
                                         "Interface imports require an explicit import source loader"});
        const auto ns = options.cpp_namespace.empty() ? std::string("cx::generated") : options.cpp_namespace;
        const auto iname = symbol(input.declaration.name);
        const std::string owner = "CxRpc_" + iname;
        if (owner.find("__") != std::string::npos)
            throw Error{input.declaration.location, "Consecutive underscores are unsupported in generated interface names"};
        Document records;
        records.file_id = input.file_id;
        for (const auto& import : input.imports)
            records.imports.push_back({import.alias, import.path, convert(import.location)});
        std::set<std::string> names;
        for (const auto& method : input.declaration.methods) {
            const auto name = symbol(method.name);
            const auto stem = owner + "_" + name;
            if (stem.find("__") != std::string::npos || !names.insert(stem).second)
                throw Error{method.location, "Method name has no distinct supported generated identifier"};
            records.declarations.push_back(parameters(stem + "_Request", method.parameters, method.location));
            records.declarations.push_back(parameters(stem + "_Results", method.results, method.location));
        }
        if (!input.imports.empty()) {
            auto source = schema::emit(records);
            if (!source) return std::unexpected(convert_error(source.error()));
            auto graph = schema::parse_import_graph(root_identity, std::move(*source), *loader);
            if (!graph) return std::unexpected(convert_error(graph.error()));
            // Keep the original method and field locations in the synthetic root.
            graph->nodes.front().document = std::move(records);
            for (auto& edge : graph->nodes.front().imports) {
                for (const auto& import : input.imports) {
                    if (edge.alias == import.alias) {
                        edge.location = convert(import.location);
                        break;
                    }
                }
            }
            auto linked = schema::link_import_graph(*graph);
            if (!linked) return std::unexpected(convert_error(linked.error()));
            records = std::move(linked->document);
        }
        auto models = schema::generate_bound_cpp(records, ns);
        if (!models) return std::unexpected(convert_error(models.error()));
        std::ostringstream out;
        out << *models << "\n#include <cx/model/capnp_service_router.hpp>\n"
            << "namespace " << ns << " {\nstruct " << owner << " {\n"
            << "  // Local single-interface namespace identity.\n"
            << "  static constexpr std::uint64_t interface_id = " << input.file_id << "ULL;\n"
            << "  static auto make_router(std::size_t capacity = " << input.declaration.methods.size() << ") {\n"
            << "    return std::make_shared<::cx::model::capnp::rpc::ServiceRouter>(capacity);\n  }\n";
        for (const auto& method : input.declaration.methods) {
            const auto name = symbol(method.name);
            const auto stem = owner + "_" + name;
            out << "  using " << name << "_Request = " << stem << "_Request;\n"
                << "  using " << name << "_Results = " << stem << "_Results;\n"
                << "  static constexpr std::uint16_t " << name << "_ordinal = " << method.ordinal << ";\n"
                << "  template<class Function> static auto bind_" << name << "(Function&& fn) {\n"
                << "    return ::cx::model::capnp::rpc::make_service_method<interface_id, "
                << name << "_ordinal, " << name << "_Request, " << name
                << "_Results>(static_cast<Function&&>(fn));\n  }\n"
                << "  template<class Function> static auto add_" << name << "(::cx::model::capnp::rpc::ServiceRouter& router, Function&& fn) {\n"
                << "    return router.add<interface_id, " << name << "_ordinal, " << name << "_Request, " << name
                << "_Results>(static_cast<Function&&>(fn));\n  }\n";
        }
        out << "};\n";
        if (iname != owner) out << "using " << iname << " = " << owner << ";\n";
        out << "} // namespace\n";
        return out.str();
    } catch (const Error& error) {
        return std::unexpected(error);
    }
}
} // namespace

std::expected<std::string, Error> generate(const InterfaceModel::Document& input, Options options) {
    return generate_impl(input, {}, nullptr, std::move(options));
}

std::expected<std::string, Error> generate(
    const InterfaceModel::Document& input, std::string root_identity,
    const schema::ImportSourceLoader& loader, Options options) {
    return generate_impl(input, root_identity, &loader, std::move(options));
}
} // namespace cx::model::capnp::interface_codegen
