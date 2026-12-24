#pragma once

#include <cx/model/capnp_interface.hpp>
#include <cx/model/capnp_import_graph.hpp>

#include <expected>
#include <string>
#include <string_view>

namespace cx::model::capnp::interface_codegen {

namespace InterfaceModel = ::cx::model::capnp::interface_model;

struct Options {
    // Qualified C++ namespace components, for example {"demo", "rpc"}.
    // Empty selects cx::generated.
    std::string cpp_namespace;
};

struct Error {
    InterfaceModel::Location location;
    std::string message;
};

// Emits C++ model declarations and local capability binding helpers for one
// parsed interface. Supported wire-model types are Bool, integer and floating
// point scalars, Text, Data, and recursively nested List(T).
// Generic and unresolved types are errors. No network transport is generated.
std::expected<std::string, Error> generate(
    const InterfaceModel::Document& document, Options options = {});

// Explicit source loader for method parameter/result types from schema imports.
std::expected<std::string, Error> generate(
    const InterfaceModel::Document& document, std::string root_identity,
    const schema::ImportSourceLoader& loader, Options options = {});

} // namespace cx::model::capnp::interface_codegen
