// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <vector>

namespace cx::feature_catalog {
struct Trial {
    std::string name, standard, source, consumer;
    std::vector<std::string> gcc_flags;
    std::string revision;
    std::string reject{};
    std::vector<std::string> diagnostics{};
};
const std::vector<Trial> &experiments();
} // namespace cx::feature_catalog
