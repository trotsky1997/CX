// SPDX-License-Identifier: Apache-2.0
#pragma once
// One CX-owned byte-oriented JSON profile. The vendor stream adapters
// are not part of CX's interface; callers parse/serialize counted bytes.
#ifdef INCLUDE_NLOHMANN_JSON_HPP_
#error "Include cx/json_profile.hpp before any nlohmann JSON header"
#endif
#define JSON_NO_IO 1
#include <nlohmann/json.hpp>
