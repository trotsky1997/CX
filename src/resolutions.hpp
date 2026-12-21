// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
inline bool wants_resolutions(const Options &o) {
    return o.command == "query" && o.query == "resolutions";
}

void require_resolutions(const Compiler &);

// One instance per compilation. Objects and module receipts keep their
// production keys. Resolution evidence is an independent, optional output.
class ResolutionCapture {
    bool enabled;
    std::unique_ptr<Temp> reports;

  public:
    explicit ResolutionCapture(bool active) : enabled(active) {}
    bool reusable(const Path &root, const string &key, const Path &source) const;
    void instrument(Strings &command);
    void finish(const Path &root, const string &key, const Path &source) const;
};

int query_resolutions(const Plan &, const Compiler &, const Options &, const Json &);
// Each returned event includes its observed instance context. Request-based
// contexts are bound to recorded source bytes; absent evidence remains explicit.
Json resolution_rows(const Json &report, const string &name, size_t limit);
} // namespace cx
