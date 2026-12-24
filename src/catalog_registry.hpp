// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "upstream.hpp"

namespace cx {
Registry local_catalog_registry(const Project *, const Options &, const string &name,
                                const Json &specification);
Json catalog_registry_listing(const Registry &, const string &query);
Json catalog_registry_detail(const Registry &, const string &name, const string &version,
                             const Json &settings = Json::object());
Json normalize_catalog_package(const Registry &, const Json &row);
Json select_catalog_record(const Registry &, const string &name, const string &version,
                            const Json &settings = Json::object());
Json catalog_record_context(const Registry &, const Json &record);
}
