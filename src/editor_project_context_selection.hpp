// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"
#include <cstdint>
#include <optional>

namespace cx::editor {

// An owning result. The source identifies the document to which compile_context
// applies. No member refers into Session or into a temporary JSON value.
struct SelectedProjectContext {
    string target;
    string configuration;
    string source;
    Json compile_context;
};

// Keep one instance per Session, and serialize access with session mutations.
// project_context is the authoritative current project description. Its
// contexts array contains objects with target, configuration, source and
// compileContext fields. An optional supported boolean defaults to true.
class ProjectContextSelection {
public:
    ProjectContextSelection() = default;
    ProjectContextSelection(const ProjectContextSelection&) = delete;
    ProjectContextSelection& operator=(const ProjectContextSelection&) = delete;

    // Apply an explicit request. target and configuration are required for a
    // positive selection. source is optional when exactly one context matches.
    // selected:false clears the selection without requiring a target.
    // Unknown, unsupported and ambiguous selections clear the old selection.
    // A supplied snapshot must match the current session snapshot.
    std::optional<SelectedProjectContext> select(
        Session& session, const Json& request,
        std::optional<std::uint64_t> expected_snapshot = std::nullopt);

    // Call after replacing project_context, before using derived facts. Returns
    // true when the tracked project description changed. A changed description
    // clears the selection and invalidates derived facts.
    bool synchronize(Session& session, bool advance_snapshot = true);

    // Returns a copy only while the recorded project description is current.
    // This check is defensive; synchronize is still required before serving facts.
    std::optional<SelectedProjectContext> current(const Session& session) const;

private:
    std::optional<Json> project_;
    std::optional<SelectedProjectContext> selected_;

    static void invalidate(Session& session, bool advance_snapshot = true);
};

} // namespace cx::editor
