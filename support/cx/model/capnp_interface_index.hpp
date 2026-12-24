#pragma once

#include <cx/model/capnp_interface.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::interface_index {

namespace InterfaceModel = ::cx::model::capnp::interface_model;

using Error = InterfaceModel::Error;

// A method together with the interface that declares its ordinal.
// Both the declaration name and the complete method are owned by the index.
struct Entry {
    std::string declaring_interface;
    InterfaceModel::Method method;
};

class Index {
public:
    // Methods are ordered by base-first traversal, with each interface visited
    // once. Within an interface, methods are ordered by ordinal.
    [[nodiscard]] std::span<const Entry> methods() const noexcept;

    [[nodiscard]] std::string_view root_name() const noexcept;

    // A name or ordinal without a declaring interface must identify exactly
    // one method in the entire index. Ambiguous and missing keys are errors.
    [[nodiscard]] std::expected<const Entry*, Error> find_name(std::string_view name) const;
    [[nodiscard]] std::expected<const Entry*, Error> find_ordinal(std::uint16_t ordinal) const;

    // Qualified lookup uses the interface that declares the method. Ordinals
    // belong to their declaring interface and may repeat in derived interfaces.
    [[nodiscard]] std::expected<const Entry*, Error> find_name(
        std::string_view declaring_interface, std::string_view name) const;
    [[nodiscard]] std::expected<const Entry*, Error> find_ordinal(
        std::string_view declaring_interface, std::uint16_t ordinal) const;

private:
    std::string root_;
    std::vector<Entry> entries_;

    friend std::expected<Index, Error> build(
        std::string_view root, std::span<const InterfaceModel::Interface> interfaces);
};

// Resolve extends names exactly as supplied in the parsed declarations. The
// caller supplies the root and all referenced interfaces, including imports.
// The result owns its data and remains valid after the input is destroyed.
// Duplicate interface names, missing bases, inheritance cycles, and duplicate
// method names or ordinals within a reachable interface are errors.
[[nodiscard]] std::expected<Index, Error> build(
    std::string_view root, std::span<const InterfaceModel::Interface> interfaces);

} // namespace cx::model::capnp::interface_index
