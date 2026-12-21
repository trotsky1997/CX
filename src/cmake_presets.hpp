// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"

namespace cx::migration {
struct ConfigurePreset {
    string generator;
    Variables cache;
};
using PresetChoices = std::map<string, ConfigurePreset>;
PresetChoices read_presets(Context &, Json &report);
std::vector<Graph> parse_cmake(Context &, const PresetChoices &);
} // namespace cx::migration
