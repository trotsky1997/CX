// SPDX-License-Identifier: Apache-2.0
#include "../src/tool_action_ref.hpp"
int main(){auto a=[i=0]() mutable{return ++i;};cx::logging_config::ToolActionRef invalid(a);return 0;}
