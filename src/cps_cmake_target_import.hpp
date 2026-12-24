// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx::cps {

enum class CMakeImportType { interface_library, static_library, shared_library, module_library, executable, unknown_library };

struct CMakeImportConfiguration {
    string configuration;
    string location;
    string implib;
    Usage usage;
};

struct CMakeTargetImport {
    string target;
    CMakeImportType type = CMakeImportType::interface_library;
    std::vector<CMakeImportConfiguration> configurations;
};

// Maps the link-library spellings returned by component_usage to CMake target
// names. Unmapped plain library names are retained as linker inputs.
using CMakeDependencyTargets = std::vector<std::pair<string, string>>;

// The selections must refer to the same component. Paths are expanded using
// the package's prefix. The caller supplies the desired CMake target name.
Result<CMakeTargetImport> cmake_target_import(
    const Package&, const std::vector<SelectedComponent>&, const string& target,
    const string& language, bool windows = false,
    const CMakeDependencyTargets& dependencies = {});

// Emits an includeable CMake fragment. No filesystem or CMake operations.
Result<string> cmake_target_import_file(const std::vector<CMakeTargetImport>&);

} // namespace cx::cps
