#pragma once
#include "cx.hpp"

namespace cx {
bool windows_cross(const string &id);
bool windows_cross(const Compiler &compiler);
string target_runner(const string &id);
string windows_runner_key();
Path mingw_tool(const Path &root, const string &name);
std::pair<Path, Strings> windows_command(const Path &exe, const Strings &args,
                                         const Options &options);
Strings windows_imports(const Path &image);
std::vector<Path> windows_libraries(const Path &image, const std::vector<Path> &roots);
void stage_pe_runtime(const Compiler &compiler, const Path &image);
} // namespace cx
