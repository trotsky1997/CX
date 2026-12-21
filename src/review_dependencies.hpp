// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "snapshot.hpp"

namespace cx {
// The change subcommand owns this selection. It must never be forwarded to
// ordinary test or replay commands as a module filter or a feature request.
struct DependencySelection {
    Strings requests;
    bool all = false;
    bool selected() const { return all || !requests.empty(); }
};

struct DependencyTrial {
    string request, manifest, contents, lock;
    Path store;
    Json evidence;
    bool active() const { return !request.empty(); }
};

int review_command(const Options &, const DependencySelection &);
Json review_inputs(const Path &root, const Json &build, const Json &observation);
Json review_coverage(const Json &prior, const Json &now, const Json &selection);
void freeze_dependencies(const Plan &, const Compiler &, const Options &, const Path &directory,
                         const Tree &, const DependencySelection &, Json &record);
std::vector<DependencyTrial> dependency_trials(const Path &, const Json &, const Tree &,
                                               const DependencySelection &);
void recheck_dependency(const Path &, const Json &, const Tree &, const DependencyTrial &);
void check_dependency_trial(const Path &, const Options &, const Json &, const DependencyTrial &);

// Install only missing source trees. A failed verification must not leave
// the newly installed alternative in the caller's content store.
class ReviewInstall {
    std::vector<std::pair<Path, string>> added;
    Path store;
    bool new_store = false;

  public:
    ReviewInstall() = default;
    ReviewInstall(const ReviewInstall &) = delete;
    void prepare(const Path &root, const DependencyTrial &);
    void commit();
    ~ReviewInstall();
};
} // namespace cx
