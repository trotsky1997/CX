// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "snapshot.hpp"

namespace cx {
// Criteria and sample bytes live separately from candidate source trees.
// Their hashes in baseline.json are part of the --require-id commitment.
void freeze_scenarios(const Plan &, const Options &, const Path &dir, const Tree &, Json &record);

class FrozenScenarios {
    std::map<string, Json> contracts;
    Tree samples;

  public:
    FrozenScenarios(const Path &dir, const Json &record, const Tree &source);
    void stage_samples(const Path &trial) const { stage(samples, trial); }
    Json run(const Tree &, const Json &record, const Path &store, const Options &,
             const string &lock, bool trace_inputs) const;
    Json compare(const Json &prior, const Json &now, bool &eligible) const;
};
} // namespace cx
