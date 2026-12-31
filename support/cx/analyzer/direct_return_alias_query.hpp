// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::analyzer {

struct DirectReturnAliasLimits {
    std::size_t functions = 128;
    std::size_t rows = 4096;
};

// Owns a single compiler Program report. All IDs are scoped to that report.
// Evidence is copied verbatim, including nested identities and unknown values.
class DirectReturnAliasQuery {
public:
    explicit DirectReturnAliasQuery(nlohmann::json report);
    nlohmann::json query(const nlohmann::json& filters = nlohmann::json::object(),
                         DirectReturnAliasLimits limits = {}) const;
private:
    nlohmann::json report_;
};

nlohmann::json direct_return_alias_query(
    const nlohmann::json& report,
    const nlohmann::json& filters = nlohmann::json::object(),
    DirectReturnAliasLimits limits = {});

} // namespace cx::analyzer
