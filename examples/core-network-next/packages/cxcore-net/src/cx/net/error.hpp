#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <string>

namespace cx::net {

struct NetError {
    std::string code;
    std::string operation;
    int native_error = 0;
};

} // namespace cx::net
