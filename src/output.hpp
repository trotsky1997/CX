#pragma once
#include "cx.hpp"
namespace cx {
string json_text(const Json &data, bool compact = false);
Json failure(const string &command, const string &code, const string &message, int exit_code = 1);
Json process_event(const Options &o, const internal::ProcessResult &execution, double wall_ms);
internal::ProcessResult run_capture(const Path &program, const Strings &args, const Path &dir);
void compiler_diagnostics(const Path &, Json &unit, const string &, bool restore,
                          const Json &structured = nullptr);
void build_diagnostics(Json &);
int audit_build(const Project &, const Options &);
void build_event(const Options &, const Json &);
Json lock_packages(const Plan &);
enum class ToolDiscovery { installed, deferred };
Json plan_preview(const Plan &, const Options &, ToolDiscovery = ToolDiscovery::installed);
Json dependency_graph(const Plan &plan, const Options &o);
Json resolution_event(const Plan &, const Options &, const Compiler *, const string &before,const Json *graph=nullptr);
inline Json resolution_event(const Plan& p,const Options& o,const Compiler& c,const string& before){return resolution_event(p,o,&c,before);}
} // namespace cx
