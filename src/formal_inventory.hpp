// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_arguments.hpp"

namespace cx::formal {
// Historical source/action inventory only, never proof admission.
int inventory_view(const CommandRequest&);
int inventory_view_error(const CommandRequest&,const std::string&);
}
