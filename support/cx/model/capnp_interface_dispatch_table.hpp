// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_interface_index.hpp>

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::interface_dispatch {

namespace InterfaceModel = ::cx::model::capnp::interface_model;
namespace InterfaceIndex = ::cx::model::capnp::interface_index;

struct Error {
    enum class Code {
        invalid_schema,
        duplicate_interface,
        missing_interface,
        inheritance_cycle,
        duplicate_method,
        unknown_method,
        unsupported_streaming
    };

    Code code;
    InterfaceModel::Location location;
    std::string message;
};

// A dispatch entry preserves the parsed document's file identity and the
// declaring interface identity. Method ordinals are scoped to that interface.
struct Entry {
    std::uint64_t schema_id;
    std::string declaring_interface;
    InterfaceModel::Method method;
};

class Table {
public:
    [[nodiscard]] std::span<const Entry> entries() const noexcept;
    [[nodiscard]] std::uint64_t schema_id() const noexcept;
    [[nodiscard]] std::string_view root_name() const noexcept;

    // Returns exactly one method for this declaring interface and ordinal.
    // Streaming requests are reported explicitly because the parsed interface
    // model and this dispatch table describe unary methods only.
    [[nodiscard]] std::expected<const Entry*, Error> find(
        std::string_view declaring_interface,
        std::uint16_t ordinal,
        bool streaming = false) const;

private:
    std::uint64_t schema_id_ = 0;
    std::string root_;
    std::vector<Entry> entries_;

    friend std::expected<Table, Error> build(
        const InterfaceModel::Document&,
        std::span<const InterfaceModel::Interface>);
};

// The supplied interfaces must include the document declaration and every
// interface referenced by reachable extends declarations. The document's
// file_id is retained as the schema identity; declaring interface names and
// method ordinals identify methods within that schema.
[[nodiscard]] std::expected<Table, Error> build(
    const InterfaceModel::Document& document,
    std::span<const InterfaceModel::Interface> interfaces);

} // namespace cx::model::capnp::interface_dispatch
