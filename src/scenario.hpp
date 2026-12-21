#pragma once
#include "cx.hpp"
namespace cx {
string compact_call(const Node &, const Options &);
void check_scenario(const Json &record);
Path scenario_directory(const Path &root, const string &label);
Json scenario_history(const Path &folder, const Json &record);
Json scenario_reference(const Path &folder, const Json &spec);
Json scenario_inputs(const Path &pkg, const Json &expected, const Strings &files);
Json call_delta(const Json &a, const Json &b);
int export_call(const Options &, const Path &, const Json &, const Path &);
int import_call(const Options &, const Path &);
Json load_overlay(const string &source);
Json preview_call(const Options &, const Path &root, const Json &overlay, const Path &trial);
int preview_command(const Options &, const Path &root);
} // namespace cx
