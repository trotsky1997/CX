// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cppfront.hpp"

namespace cx::msvc {
using Cpp2Translations = std::vector<std::shared_ptr<const Cpp2Translation>>;

// Pure planning/composition helpers. They do not locate or run a compiler.
bool has_cpp2_stages(const Json& input);
Strings cpp2_frontend_arguments(const Json& unit);
Strings cpp2_strict_arguments(const Json& unit, const Cpp2Translation& translation);
Json cpp2_stage_plan(const Path& root, const Json& input);
Json cpp2_generated_unit(const Json& unit, const Cpp2Translation& translation);

// Built-in translation and an actual hosted CXC Strict syntax invocation are
// mandatory before this returns units for cl.exe. This is a local hosted
// precondition, not a claim about MSVC target layout or runtime safety.
Json prepare_cpp2_stages(const Path& root, const Json& input, const Options&,
                         Json& reports, Cpp2Translations& translations);
void map_cpp2_diagnostics(Json& diagnostics, const Cpp2Translations&, const Path& cwd);
} // namespace cx::msvc
