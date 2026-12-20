#pragma once
#include "cx.hpp"

namespace cx {
Strings safety_flags(const Node &, const Compiler &);
Json safety_policy(const Plan &, const Compiler &, Options &);
int describe_safety(const Plan &, const Options &);
} // namespace cx
