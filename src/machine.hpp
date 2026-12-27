// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace cx {
struct Machine {
    std::string id, os, arch, abi;
    // JSON materialization is defined where the actual JSON type is available.
    auto data() const;
};
} // namespace cx
