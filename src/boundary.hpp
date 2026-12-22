#pragma once
#include "cx.hpp"
namespace cx {
internal::ProcessResult run_input(const Path &, const Strings &, const Path &, const string &);
std::map<string, string> boundary_sources(const Node &, const Options &);
int examine_boundary(const Plan &, const Compiler &, const Options &,
                     const std::map<string, Path> &);
} // namespace cx
