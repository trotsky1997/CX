// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "tool_action_ref.hpp"

namespace cx::logging_config {
// Synchronous: action is borrowed, called inline at most once, never saved.
int logged_operation(const Json&,const Path&,const string& command,const string& target,
                     const ToolActionRef& action);
int logged_tool(const Path& directory,const string& command,const string& target,
                const ToolActionRef& action);

// The temporary callable remains alive throughout the synchronous call.
template<class F>
int logged_operation(const Json& config,const Path& directory,const string& command,
                     const string& target,const F& action) {
    const ToolActionRef borrowed(action);
    return logged_operation(config,directory,command,target,borrowed);
}
template<class F>
int logged_tool(const Path& directory,const string& command,const string& target,
                const F& action) {
    const ToolActionRef borrowed(action);
    return logged_tool(directory,command,target,borrowed);
}
}
