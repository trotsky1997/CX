#pragma once
#include "upstream.hpp"

namespace cx {
Registry conan_registry(const string &name, const Json &spec, const Options &options,
                        const Path &mirror = {});
void check_conan_remote(const Registry &);
Json conan_listing(const Registry &, const string &query);
Json conan_package(const Registry &, const string &name, const string &at, bool installing);
void conan_patches(const Registry &, const Json &source, const Path &dest);
Json conan_yaml(const string &text, const string &label);
bool conan_range(const string &);
bool conan_newer(const string &, const string &);
string conan_select(const Strings &, const string &);
void conan_options(Json &record, const Json &overrides);
Json conan_python(const string &text, const string &name, const string &version, const Json &data);
void conan_sources(Json &recipe, const Json &data, const string &version, const string &folder,
                   bool remote);
} // namespace cx
