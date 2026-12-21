#pragma once
#include "cx.hpp"

namespace cx {
bool semantic_safety(const Plan &, const Options &);
bool clang_index(const Options &);
// Returns true if this frontend job must produce an audit stream.
[[nodiscard]] bool enforce_safety(Strings &, const Options &, const Compiler &, const Node &);
void attach_safety_report(Strings &, const Options &, const Node &, const Path &file,
                          const Path &cwd);
int run_checked(const Plan &, const Compiler &, Options &);
int explain_safety(const Options &);
void annotate_safety(Json &diagnostics);
void describe_checks(Json &, const Plan &, const Options &);
Strings safety_flags(const Node &, const Compiler &);
Json safety_policy(const Plan &, const Compiler &, Options &);
int describe_safety(const Plan &, const Options &);
} // namespace cx
