// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxdap_transport.hpp"
namespace cx::debug {
int debug_terminal(Engine&, const LaunchOptions&, DebugInput&, std::ostream& program_output,
                   std::ostream& debugger_output);
}
