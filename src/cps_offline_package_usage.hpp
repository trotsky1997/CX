// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
namespace cx::cps {
// Ordinary resolver over a complete explicit local package set. The normal
// reader loads adjacent supplements of those packages. Missing dependencies
// remain resolver errors; no dependency-package path search/fetch occurs.
Result<Resolution> offline_package_usage(const std::vector<Path>& descriptors,
    const Strings& requested,const ResolveOptions& options={});
}
