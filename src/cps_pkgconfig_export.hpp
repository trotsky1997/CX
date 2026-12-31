// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_values.hpp"

namespace cx::cps {

struct PkgConfigExportOptions {
    string name;
    string description;
    string url;
    string version;

    // Optional installed prefix. Absolute paths in Usage beneath this prefix
    // are written as paths relative to ${prefix}. An empty value leaves
    // absolute paths absolute.
    string installation_prefix;

    // Relative path from the .pc file's directory to the installed prefix.
    // Used only when installation_prefix is nonempty. Defaults to ".".
    string prefix_from_pcfile = ".";
};

// Creates pkg-config text from explicitly resolved usage. Public compile and
// link usage goes into Cflags and Libs; private link usage goes into
// Libs.private. The function only generates text and performs no I/O.
// Unsupported metadata or values return a stable Error code.
Result<string> pkgconfig_export(const Usage& public_usage,
                                const Usage& private_usage,
                                const PkgConfigExportOptions& options);

} // namespace cx::cps
