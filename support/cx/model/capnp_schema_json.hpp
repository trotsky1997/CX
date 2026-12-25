// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"
#include "capnp_evolution.hpp"
#include "codec.hpp"

#include <string>

namespace cx::model::capnp::schema {

// Export the source-level schema as an owning JSON value. IDs are fixed-width
// hexadecimal strings, and absent optional values are represented by null.
// Arrays retain the order of the corresponding AST vectors. Locations use
// the parser's byte offsets and one-based lines and columns.
::cx::json::value schema_json(const Document& document);

// Serialize the same representation using the project's JSON writer.
std::string schema_json_text(const Document& document);

// Owning source evolution report, with stable symbolic change kinds and null
// locations for absent sides. Classification is exactly the report's policy.
::cx::json::value evolution_json(const EvolutionReport& report);
std::string evolution_json_text(const EvolutionReport& report);

// Source-to-report service used by the local CLI. Parse errors identify which
// input failed, without fetching imports or generating a partial report.
struct EvolutionSourceError {
    enum class Side { before, after };
    Side side;
    Error error;
};
std::expected<std::string, EvolutionSourceError> evolution_json_sources(
    std::string_view before, std::string_view after, ParseLimits limits = {});

} // namespace cx::model::capnp::schema
