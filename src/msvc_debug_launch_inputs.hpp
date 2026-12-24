// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_backend.hpp"
#include "cxdbg.hpp"
namespace cx::msvc {
// Same executable/argv/cwd/environment model as the normal MSVC run action.
// No PID, attach address or remote symbol source is an input.
Json debug_launch_inputs(const Json& toolchain, const Json& target, const Strings& arguments = {});
debug::LaunchOptions debug_launch_options(const Json& inputs);
}
