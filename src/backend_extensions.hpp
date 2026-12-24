// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_backend.hpp"
#include "editor_protocol.hpp"
namespace cx::msvc {
Json response_action(const Json& action,const Path& response_file,std::size_t threshold=24000);
Json native_graph(const Json& toolchain,const Json& project);
Json compilation_database(const Json& plan);
int execute_action(const Json& action);
int run_target(const Json& toolchain,const Json& target,const Strings& arguments);
Json run_action(const Json& toolchain,const Json& target,const Strings& arguments);
}
namespace cx::editor {
Json negotiated_capabilities(const Session& session);
Json project_configuration(const Path& root,const Json& request);
}
