// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "interactive.hpp"
namespace cx {
struct InterpreterCommand {
    Path executable, directory;
    Strings arguments;
    bool json_lines = false;
};
// This same planner is consumed by the actual interpret route. It never starts
// a tool, opens a project or creates a compilation action.
InterpreterCommand interpreter_command(const Options&, const InteractiveOptions&, const Path& component, const Path& cwd);
int interpret_interactive(const Options&, const InteractiveOptions&);
}
