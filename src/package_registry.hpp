// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "upstream.hpp"

namespace cx {
// Recipe providers use the same transport for a Git snapshot, a directory
// mirror, an HTTPS service and replay of its project-local metadata.
string canonical_registry(const string &);
bool package_registry(const string &format);
Registry catalog_registry(const Project *, const Options &, const string &name, const Json &spec,
                          const Path &directory = {});
string catalog_document(const Registry &, const string &relative, const string &url = {},
                        size_t limit = 8u * 1024 * 1024, const Strings &headers = {},
                        bool optional = false);
bool catalog_has(const Registry &, const string &relative);
string catalog_layout(const Path &directory, const GitDocuments *docs = nullptr);
bool catalog_member(const string &path);
Json catalog_listing(const Registry &, const string &query, const Machine &);
Json catalog_detail(const Registry &, const string &name, const string &version, const Machine &,
                    bool installing, const Json &settings);
Json windows_catalog_listing(const Registry &, const string &query, const Machine &);
Json windows_catalog_detail(const Registry &, const string &name, const string &version,
                            const Machine &, bool installing);
Json homebrew_listing(const Registry &, const string &query, const Machine &);
Json homebrew_detail(const Registry &, const string &name, const string &version, const Machine &,
                     bool installing);
Json conda_listing(const Registry &, const string &query, const Machine &);
Json conda_detail(const Registry &, const string &name, const string &version, const Machine &,
                  bool installing, const Json &settings);
} // namespace cx
