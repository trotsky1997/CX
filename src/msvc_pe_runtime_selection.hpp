// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_runtime_dll_stage.hpp"

#include <string>
#include <vector>

namespace cx::msvc {

// These records are supplied by the caller from an explicitly installed
// component's import metadata and its allowed local runtime material. This
// selector does not inspect PE files, search directories, or discover files.
struct PeRuntimeComponent {
    std::string dependency;
    std::string architecture;
    std::string configuration;
    std::vector<std::string> imported_dlls;
    std::vector<RuntimeDllDeclaration> runtime_dlls;
};

struct PeRuntimeSelectionInput {
    std::string architecture;
    std::string configuration;
    std::vector<std::string> imports;
    // DLL names known to be provided by the operating system.
    std::vector<std::string> system_dlls;
    // DLL names intentionally satisfied through import libraries. These are
    // recorded separately and never selected for runtime staging.
    std::vector<std::string> import_library_dlls;
    std::vector<PeRuntimeComponent> components;
};

struct PeRuntimeSelection {
    std::string architecture;
    std::string configuration;
    std::vector<RuntimeDllDeclaration> declarations;
    std::vector<std::string> system_imports;
    std::vector<std::string> import_library_imports;
    Json diagnostics = Json::array();
    bool ok = false;
};

// Match only the names in the supplied records, case-insensitively. A local
// runtime declaration is selected only when its owning component matches the
// requested architecture and configuration. Ambiguity and unresolved imports
// are errors; no filesystem or network lookup is performed.
PeRuntimeSelection select_pe_runtime_dlls(const PeRuntimeSelectionInput&);

} // namespace cx::msvc
