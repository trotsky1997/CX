// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <filesystem>
#include <vector>

namespace cx::fmt::editorconfig {
struct PathDiagnostic {
    std::filesystem::path path;
    std::size_t line = 1;
    std::string message;
};

struct PathResult {
    Style style;
    std::vector<PathDiagnostic> diagnostics;
    bool ok() const { return diagnostics.empty(); }
};

// Relative files are resolved against root. Absolute files must be within root.
// The file need not exist. Symlinks and parent components are rejected.
// At most 1 MiB is read from each .editorconfig file.
PathResult style_for_file(const std::filesystem::path& root,
                          const std::filesystem::path& file,
                          const Style& base);
} // namespace cx::fmt::editorconfig
