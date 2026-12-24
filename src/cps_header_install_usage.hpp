// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_install_package_layout.hpp"

namespace cx::cps {

// One explicitly declared public include root. Header paths may be absolute or
// relative to source_root. install_include is relative to the package prefix.
struct PublicHeaderRoot {
    string component;
    Path source_root;
    Path install_include;
    std::vector<Path> headers;
};

struct HeaderInstallFile {
    string package;
    string component;
    Path source;
    Path destination; // Prefix-relative.
};

struct HeaderInstallUsage {
    NativePackageLayout layout;
    std::vector<HeaderInstallFile> files;
};

// Augment an owning, unsplit CPS description with installed include usage.
// Existing component declarations, dependencies and native bindings are retained.
// Only listed headers are mapped. No filesystem operations are performed.
Result<HeaderInstallUsage> export_header_install_usage(
    NativePackageLayout layout, const std::vector<PublicHeaderRoot>& roots);

} // namespace cx::cps
