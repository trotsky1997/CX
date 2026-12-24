// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_import_types.hpp"

#include <expected>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {

struct LinkedProvenance {
    std::string origin;
    std::string original_qualified_name;
    std::string linked_qualified_name;
    Location location;
};

struct LinkedDocument {
    Document document;
    std::vector<LinkedProvenance> provenance;
};

// Link the declarations of an already loaded graph into one standalone document.
// The root retains its names and file ID. Imported top-level names are renamed
// deterministically when necessary. Provenance includes nested declarations.
std::expected<LinkedDocument, Error> link_import_graph(const ImportGraph& graph);

} // namespace cx::model::capnp::schema
