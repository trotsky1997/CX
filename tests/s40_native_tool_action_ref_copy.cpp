// SPDX-License-Identifier: Apache-2.0
#include "../src/tool_action_ref.hpp"
int main(){const auto a=[](){return 1;};cx::logging_config::ToolActionRef original(a);cx::logging_config::ToolActionRef invalid(original);return 0;}
