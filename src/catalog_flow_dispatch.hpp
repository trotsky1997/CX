// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_flow.hpp"
namespace cx::upstream_native {
Catalog load_catalog_input(const Path &, const Bounds & = {});
std::vector<Catalog> catalog_inputs(const Options &);
std::vector<Path> catalog_input_paths(const Options &);
bool is_catalog_flow(const string &);
Json dispatch_catalog_flow(const string &operation, const Json &request);
Json catalog_flow_request(const Options &);
}
