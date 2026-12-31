// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include "filesystem.hpp"

namespace cx::msvc {

// Appends PCH compiler arguments. `outputs` is an array of {kind,path} records;
// create adds an output record and use adds a dependency record. Throws
// std::invalid_argument for malformed or incompatible PCH requests.
void append_pch_arguments(const Json& unit, const Path& directory,
                          Strings& arguments, Json& metadata, Json& outputs);

} // namespace cx::msvc
