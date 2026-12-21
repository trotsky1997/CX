// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "package_registry.hpp"
#include <string_view>

// Provider implementations keep native metadata under their format name.
// A recipe describes a verified file tree. No installer is ever run.
namespace cx::winfeed {
string lower(string);
string encode(std::string_view, bool keep_slashes = false);
bool component(std::string_view);
bool contains(const string &, const string &);
bool windows(const Machine &, Json &detail);
string text(const Json &, const string &);
Strings strings(const Json &);
Strings paths(const Registry &, const string &prefix, const string &extension);
void validate_url(const string &);
string integrity(string algorithm, string hex);
Json payload(const string &url, const string &digest, const string &filename, const string &strip,
             bool raw, const Json &deps, const Json &identity);
Json detail(const Registry &, const string &name, const string &at, Strings versions,
            const Machine &target);
Json winget(const Registry &, const string &, const string &, const Machine &, bool list);
Json scoop(const Registry &, const string &, const string &, const Machine &, bool list);
Json chocolatey(const Registry &, const string &, const string &, const Machine &, bool list);
Path unpack_chocolatey(const Path &extracted, const Path &scratch, Json &record);
} // namespace cx::winfeed
