// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::msvc {

// Plans one target/architecture/configuration/runtime combination.
// Request fields: target, architecture, configuration, runtime, header,
// creator (source path), outputDirectory. Optional forceInclude defaults to true.
// Units use source, language, flags (the complete effective compiler argument
// array before PCH arguments), and optionally kind, module and headerUnit.
// runtime is MD, MDd, MT or MTd, with an optional leading / or -.
// Returns {ok, units, groups, errors}. On failure units are unchanged and groups
// is empty. Paths are interpreted relative to directory. No filesystem I/O occurs.
Json plan_pch_configuration(const Path& directory, const Json& request, const Json& units);

} // namespace cx::msvc
