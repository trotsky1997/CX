// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::analyzer {

struct DirectCallConstantLimits {
    std::size_t rows = 4096;
};

// Owns one compiler Program. IDs are scoped to that Program.
class DirectCallConstantQuery {
public:
    explicit DirectCallConstantQuery(nlohmann::json report);
    nlohmann::json query(const nlohmann::json& filters = nlohmann::json::object(),
                         DirectCallConstantLimits limits = {}) const;
private:
    nlohmann::json report_;
};

nlohmann::json direct_call_constant_query(
    const nlohmann::json& report,
    const nlohmann::json& filters = nlohmann::json::object(),
    DirectCallConstantLimits limits = {});

} // namespace cx::analyzer
