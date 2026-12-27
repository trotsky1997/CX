// SPDX-License-Identifier: Apache-2.0
#pragma once
// One CX-owned byte-oriented JSON profile. The vendor stream adapters
// are not part of CX's interface; callers parse/serialize counted bytes.
#ifdef INCLUDE_NLOHMANN_JSON_HPP_
#error "Include cx/json_profile.hpp before any nlohmann JSON header"
#endif
#define JSON_NO_IO 1
// std::any is not a CX JSON conversion capability. This is independent
// of the actual language RTTI capability and does not disable it.
#define JSON_HAS_STD_ANY 0
// The real number lexer uses errno/ERANGE before its later pointer block.
#include <cerrno>
#include <nlohmann/json.hpp>
