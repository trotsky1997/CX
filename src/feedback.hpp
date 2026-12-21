#pragma once
#include "cx.hpp"
#include <chrono>

namespace cx {
// CI always rechecks the case after building and running the selected tests.
class Feedback {
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    Json spec_, reference_, local_, validation_;
    string revision_, id_, contract_, reference_id_;
    bool stale_ = false;
    long long elapsed() const;
    void unchanged(const Project &project);
    Json observation(const Json &event, int code) const;

  public:
    void begin(const Project &project, const Options &options);
    void observe(const Project &project, const Json &event, int code, bool first);
    void blocked(const string &reason);
    bool finish(const Project &project, const Options &options, Json &report, int status);
};

int summarize_feedback(const Options &options);
} // namespace cx
