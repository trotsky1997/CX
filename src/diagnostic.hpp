#pragma once

#include "cx.hpp"
#include <string_view>

namespace cx {
struct DiagnosticPatternPolicy;
// Keep the original stream for dependency checks and verbose debugging.
// Semantic diagnostics are computed once from this same invocation.
string compile_source(const Compiler &, const Path &project, const Path &cwd, const Path &source,
                      const Strings &args, const string &action, Json &diagnostics,
                      const Options &, const DiagnosticPatternPolicy *policy = nullptr,
                      Json *compile_facts = nullptr);
// Save the actual per-unit analysis materials outside sources.
void publish_compile_facts(const Path&, const Options&, Json& summary);
Json diagnostic_rows(const string &kind, const string &raw, Json records = nullptr);
Json diagnostic_help(const string &code);
[[noreturn]] void fail_source(const string &kind, const string &message, const Path &input,
                              const Path &cwd, const Options *options = nullptr);
void describe_locations(Json &records);
void join_diagnostic_facts(const Path &stream, const Path &cwd, const Path &input, Json &rows);
void describe_ownership(Json &records, const Path &input);
string render_diagnostics(const Json &records, bool color = false);
void print_diagnostics(const Json &records);
bool user_diagnostic(const string &kind, const Json &records);
string diagnostic_summary(const Json &records);
void remap_cpp2_diagnostics(const Options &, Json &records);
} // namespace cx
