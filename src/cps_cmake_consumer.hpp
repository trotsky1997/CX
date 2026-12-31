// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_values.hpp"

namespace cx::cps {

struct CMakeConsumerOptions {
    string target;
    // Optional absolute installation prefix. Paths beneath it are emitted
    // relative to the directory containing the generated include.
    string installation_prefix;
    // Relative path from the generated include's directory to the prefix.
    string prefix_from_include = ".";
};

// Pure text export. Paths in Usage must be absolute. No files are read or
// written. The caller supplies the target name and writes the returned text.
// Unsupported usage fields and values produce an Error with a stable code.
Result<string> cmake_consumer(const Usage&, const CMakeConsumerOptions&);

} // namespace cx::cps
