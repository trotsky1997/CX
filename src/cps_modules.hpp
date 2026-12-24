// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx::cps::modules {

// The caller supplies every field. This model never infers ABI identity from
// a compiler executable, artifact, or filename.
struct Identity {
    string target;
    string compiler;
    string toolset;
    string crt;
    string configuration;
};

struct Request {
    Path metadata_path;
    Identity identity;
};

// A component without cpp_module_metadata returns an empty optional. When it
// has metadata, the attribute must be an object of the form:
// {"path":"...", "identity":{"target":"...", "compiler":"...",
//  "toolset":"...", "crt":"...", "configuration":"..."}}.
// The metadata file is not opened or interpreted.
Result<std::optional<Request>> request(const Package&, const SelectedComponent&,
                                       const Identity& caller);

} // namespace cx::cps::modules
