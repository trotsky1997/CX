// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx::msvc {
Json discover(const Path& root, const Json& request);
Json compile_action(const Json& toolchain, const Json& unit);
Json link_actions(const Json& toolchain, const Json& target);
Json source_dependencies(const Path& file, const Path& directory);
Json module_actions(const Json& toolchain, const Json& project);
Json diagnostics(const string& text, const Path& directory);
Json abi_profile(const Json& request);
Json debug_configuration(const Json& toolchain, const Json& target);
Json make_plan(const Path& root, const Json& input, bool syntax_only = false);
Json project_input(const Path&, const Json&, const Options&, const Json* descriptor = nullptr,
                   const string& package_id = "app", bool generated_ready = false, bool defer_modules = false);
Json workspace_input(Project&, const string& selected, const Options&);
Json rebuild_manifest_input(const Path&, const Json& request, const Options&);
int command(const Options&);
int project_command(const Path&,const Json&,const Options&);
int project_command(Project&, const string& selected, const Options&);
} // namespace cx::msvc
