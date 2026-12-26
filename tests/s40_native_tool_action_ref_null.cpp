// SPDX-License-Identifier: Apache-2.0
#include "../src/tool_action_ref.hpp"
int main(){int (*null_action)()=nullptr;cx::logging_config::ToolActionRef invalid(null_action);return 0;}
