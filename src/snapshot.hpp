#pragma once
#include "cx.hpp"

namespace cx {
using Tree = std::map<string, string>;
bool implementation(const string &file);
Tree snapshot(const Path &dir);
Tree snapshot(const Path &dir, const std::set<string> &formal_manifests);
Json digests(const Tree &files);
void stage(const Tree &tree, const Path &dest);
Strings modified(const Tree &prior, const Tree &now);
Tree apply_overlay(const Path &root, const Tree &base, const Json &patches, bool code_only);
void stage_packages(const Path &from, const Path &workspace);
} // namespace cx
