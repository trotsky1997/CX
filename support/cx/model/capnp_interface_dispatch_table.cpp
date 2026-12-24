// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_interface_dispatch_table.hpp>

#include <algorithm>
#include <utility>

namespace cx::model::capnp::interface_dispatch {
namespace {

Error from_index_error(const InterfaceIndex::Error& error) {
    Error::Code code = Error::Code::invalid_schema;
    const auto& message = error.message;
    if (message.find("duplicate interface") != std::string::npos)
        code = Error::Code::duplicate_interface;
    else if (message.find("missing") != std::string::npos ||
             message.find("not found") != std::string::npos)
        code = Error::Code::missing_interface;
    else if (message.find("cycle") != std::string::npos)
        code = Error::Code::inheritance_cycle;
    else if (message.find("duplicate method") != std::string::npos ||
             message.find("duplicate ordinal") != std::string::npos)
        code = Error::Code::duplicate_method;
    return Error{code, error.location, error.message};
}

} // namespace

std::span<const Entry> Table::entries() const noexcept {
    return entries_;
}

std::uint64_t Table::schema_id() const noexcept {
    return schema_id_;
}

std::string_view Table::root_name() const noexcept {
    return root_;
}

std::expected<const Entry*, Error> Table::find(
    std::string_view declaring_interface,
    std::uint16_t ordinal,
    bool streaming) const {
    if (streaming)
        return std::unexpected(Error{
            Error::Code::unsupported_streaming, {},
            "Streaming interface methods are unsupported"});

    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [&](const Entry& entry) {
            return entry.declaring_interface == declaring_interface &&
                   entry.method.ordinal == ordinal;
        });
    if (found == entries_.end())
        return std::unexpected(Error{
            Error::Code::unknown_method, {}, "Unknown interface method ordinal"});
    return &*found;
}

std::expected<Table, Error> build(
    const InterfaceModel::Document& document,
    std::span<const InterfaceModel::Interface> interfaces) {
    if (document.declaration.name.empty())
        return std::unexpected(Error{
            Error::Code::invalid_schema, document.declaration.location,
            "Document interface name is empty"});

    const auto root = std::find_if(interfaces.begin(), interfaces.end(),
        [&](const InterfaceModel::Interface& interface) {
            return interface.name == document.declaration.name;
        });
    if (root == interfaces.end())
        return std::unexpected(Error{
            Error::Code::missing_interface, document.declaration.location,
            "Document interface is absent from the supplied interface set"});

    const auto index = InterfaceIndex::build(document.declaration.name, interfaces);
    if (!index)
        return std::unexpected(from_index_error(index.error()));

    Table table;
    table.schema_id_ = document.file_id;
    table.root_ = std::string(index->root_name());
    table.entries_.reserve(index->methods().size());
    for (const auto& method : index->methods()) {
        table.entries_.push_back(Entry{
            document.file_id, method.declaring_interface, method.method});
    }
    return table;
}

} // namespace cx::model::capnp::interface_dispatch
