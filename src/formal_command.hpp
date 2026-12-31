// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_arguments.hpp"

namespace cx::formal {
int command(const CommandRequest&);
int entry(const std::vector<std::string>& args);
}
