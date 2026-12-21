// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
struct Inputs;

// Reuse digests already read by the compiler pipeline. Only the SQLite
// evidence row contains individual paths. Public reports expose a digest.
class EvidenceInputs {
    Path root;
    string root_prefix, names;
    Json files = Json::object();
    size_t external = 0;
    bool complete = true;
    void remember(const string &, const string &);
    void declared(const Path &);

  public:
    EvidenceInputs(const Plan &, const Options &);
    void include(Inputs &);
    void record(Inputs &, const Options &, Json &summary, Json *observed = nullptr);
};
void derived_evidence(const Path &, const string &key, Json &, const string &input_id,
                      Json fallback = nullptr);
Json diagnostic_inputs(const Path &);
Json evidence_freshness(const Path &, const Json &record, const Json &legacy_sources);
string project_names_readonly(const Path &, bool &complete);
Json graph_rows(const Path &, const Json &summary, const string &kind, const string &name);
} // namespace cx
