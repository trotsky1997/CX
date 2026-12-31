// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_arguments.hpp"

namespace cx::formal {
// Historical views never launch CXC, write a receipt, or grant admission.
int historical_view(const CommandRequest&);
int historical_view_error(const CommandRequest&,const std::string& reason);
}
