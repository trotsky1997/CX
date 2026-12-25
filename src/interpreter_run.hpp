// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "interpreter_command.hpp"
#include <optional>

namespace cx {
struct InterpreterRunRequest {
    Path source, directory, project_root, package_directory;
    std::vector<Path> sources;
    Json configuration = Json::object();
    bool cpp2 = false, c_source = false, gnu_c = false;
    bool argv_mode = false;
    string program_name;
    string compile_device;
    string entry = "main";
    std::uint64_t steps = 1000000, depth = 128, memory = 16777216,
                  objects = 65536, output = 1048576, input = 16777216;
    int cpp = 23;
    int c_standard = 23;
    Strings frontend_arguments;
    Strings entry_arguments;
    Strings program_arguments;
};
string run_execution_mode(const Options&, const Json& configuration);
// These functions also build the actual product invocation. No compiler query,
// machine-code action, project generator or dependency resolution occurs here.
InterpreterRunRequest interpreter_run_request(const Options&, const Json& configuration,
    const Path& source, const Path& package_directory, const Path& invocation_directory);
InterpreterRunRequest interpreter_run_request(const Options&, const Json& configuration,
    const std::vector<Path>& sources, const Path& package_directory, const Path& invocation_directory);
InterpreterCommand interpreter_run_command(const Options&, const InterpreterRunRequest&, const Path& cxc);
// nullopt leaves the existing compile path in charge.
std::optional<int> interpret_run(const Options&, const Path& manifest_directory = {});
}

