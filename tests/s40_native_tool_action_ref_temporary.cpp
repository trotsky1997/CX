// SPDX-License-Identifier: Apache-2.0
#include "../src/tool_action_ref.hpp"
int main(){cx::logging_config::ToolActionRef invalid([](){return 1;});return 0;}
