// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Import explicitly supplied compiler observations into an editor session. The
// report is interpreted by cxc_type_facts; documents must be the exact unsaved
// document objects whose versions and text were used by the compiler.
struct TspImportResult {
    bool ok = false;
    std::uint64_t snapshot = 0;
    Json facts = Json::object();
    Json error = nullptr;
};

TspImportResult import_tsp_type_facts(Session& session,
                                      const Json& compiler_report,
                                      const Json& documents,
                                      std::uint64_t snapshot, const Path& compiler_directory = {});

// Adapter entry points use the existing TSP request dispatcher and return its
// normal computed/declared response shape.
Json imported_tsp_computed(Session& session, const Json& params);
Json imported_tsp_declared(Session& session, const Json& params);
Json imported_tsp_expected(Session& session, const Json& params);

} // namespace cx::editor
