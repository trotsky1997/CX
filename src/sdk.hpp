#pragma once
#include "cx.hpp"
namespace cx {
int manage_sdk(const Options &);
void exec_sdk(const string &, Strings);
string active_sdk();
// Resolve only the selected official Linux SDK launcher, through the existing SDK inspector.
Json packaged_cxc_driver(const Path &selected);
Json export_sdk_files(const Path &stage, const string &target);
void install_sdk_files(const Path &dir, const Json &tools, const Json &request,
                       const string &target);
bool target_installed(const string &id);
Path target_bundle(const string &id, string &digest, bool deep = false);
} // namespace cx
