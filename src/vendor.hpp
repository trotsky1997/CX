#pragma once
#include "upstream.hpp"
namespace cx {
using SourceSnapshots = std::map<Path, Json>;
string dependency_alias(const Node &owner, const Node &dependency);
Json vendor_record(const Plan &plan, const Node &node, SourceSnapshots &snapshots,
                   size_t depth = 0);
void validate_vendor(const Json &record, size_t depth = 0);
Json validate_interface(const Path &dir, const Json &description, const string &name);
Path native_git_source(Plan &, const Options &, const Json &);
string restore_vendor(UpstreamResolver &resolver, const Node &owner, const string &key,
                      const Json &entry, bool native);
} // namespace cx
