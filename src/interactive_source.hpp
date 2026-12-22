#pragma once
#include "interactive.hpp"

namespace cx::session {
struct Binding {
    string name, declaration, type;
};

// A successful cell replaces the snapshot. No previous initializer or statement
// is executed while restoring it. :save is the one operation that emits history.
struct History {
    Strings headers, imports, scopes, accepted;
    std::vector<Binding> bindings;
    string snapshot;
    Json variables() const;
    string program(const string &body, bool exporting = false, bool declaring = false) const;
    string submit(const string &input, bool type, bool expression, InteractiveBuild &cell);
    string receive(internal::ProcessResult &execution);
};
} // namespace cx::session
