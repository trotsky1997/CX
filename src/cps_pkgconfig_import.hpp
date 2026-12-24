// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
namespace cx::cps {
struct PkgConfigImportOptions {
    string name, component = "main", language = "cpp";
    std::size_t max_bytes = 1024u*1024u, max_expanded_bytes = 4u*1024u*1024u, max_flags = 8192, max_depth = 32;
};
struct PkgConfigImport { Json descriptor, metadata; };
// Parse only supplied local .pc text. No pkg-config, shell, compiler, download
// or variable command expansion is invoked. Nonempty Requires.private/Conflicts
// need a separate compatibility model and are explicit unsupported errors.
// Libs.private is represented by an optional <component>-static entry point.
Result<PkgConfigImport> pkgconfig_import(std::string_view, const Path& source,
                                        const PkgConfigImportOptions& = {});
}
