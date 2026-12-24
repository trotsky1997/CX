#pragma once
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::interface_model {

struct Location {
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Error {
    Location location;
    std::string message;
};

struct Type {
    std::string name;
    std::vector<Type> arguments;
};

struct Parameter {
    std::string name;
    Type type;
    Location location;
};

struct Method {
    std::string name;
    std::uint16_t ordinal = 0;
    std::vector<Parameter> parameters;
    std::vector<Parameter> results;
    Location location;
};

struct Interface {
    std::string name;
    std::vector<std::string> extends;
    std::vector<Method> methods;
    Location location;
};

struct Import {
    std::string alias, path;
    Location location;
};

struct Document {
    std::uint64_t file_id = 0;
    Interface declaration;
    std::vector<Import> imports;
};

struct ParseLimits {
    std::size_t max_bytes = 2 * 1024 * 1024;
    std::size_t max_tokens = 100000;
    std::size_t max_depth = 64;
};

// Parses a file ID, optional using/import declarations, and one interface.
// Other top-level declarations remain outside this interface subset.
std::expected<Document, Error> parse(std::string_view source, ParseLimits limits = {});

} // namespace cx::model::capnp::interface_model
