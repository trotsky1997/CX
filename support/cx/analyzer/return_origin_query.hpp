// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::analyzer {

struct ReturnOriginLimits {
    std::size_t functions = 128;
    std::size_t rows = 4096;
};

// Owns one compiler report. Symbol and instruction IDs are meaningful only
// within this report. Queries never resolve identities from source text.
class ReturnOriginQuery {
public:
    explicit ReturnOriginQuery(nlohmann::json report);
    nlohmann::json query(const nlohmann::json& filters = nlohmann::json::object(),
                         ReturnOriginLimits limits = {}) const;
private:
    nlohmann::json report_;
};

nlohmann::json return_origin_query(const nlohmann::json& report,
                                  const nlohmann::json& filters = nlohmann::json::object(),
                                  ReturnOriginLimits limits = {});

} // namespace cx::analyzer
