// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::feature_catalog {
struct Trial {
    string name, standard, source, consumer;
    Strings gcc_flags;
    string revision;
    string reject{};
    Strings diagnostics{};
};
const std::vector<Trial> &experiments();
} // namespace cx::feature_catalog
