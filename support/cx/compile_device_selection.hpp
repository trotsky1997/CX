// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
namespace cx {
struct CompileDeviceSelection {
    std::string requested, family, device, backend, reason;
    bool configured() const noexcept { return !requested.empty(); }
};
}
