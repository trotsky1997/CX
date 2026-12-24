// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::formal {
struct Toolchain {
    string lean, lake;
};
struct Project {
    Path descriptor;
    Strings roots;
    std::map<string, string> modules;
    Toolchain toolchain;
    Strings theorems, axioms;
};

// Paths in the descriptor are portable relative paths. The descriptor's parent
// is the project root. Tool paths, when supplied, follow the same rules.
Project parse(const string& source, const Path& descriptor);
Project load(const Path& descriptor);
Json describe(const Project& project);
string canonical(const Project& project);
Path resolve(const Project& project, const string& relative);

// Returns relative filenames and their complete contents. Refuses to plan over
// existing artifacts. The caller owns directory creation and exclusive writes.
std::map<string, string> initial_files(const Path& directory, const string& toolchain);
} // namespace cx::formal
