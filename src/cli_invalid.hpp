// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace cx::cli {
struct Invalid {
    int status;
    std::string message;
};
}
