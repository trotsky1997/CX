#pragma once

namespace cx::feedback {
struct Facts {
    bool covered, collected, observed, stale, diverged, failed;

    constexpr bool complete() const {
        return covered && collected && observed && !stale && !diverged;
    }

    constexpr const char *status() const {
        if (stale)
            return "stale";
        if (diverged)
            return "diverged";
        if (!complete())
            return "blocked";
        return failed ? "failed" : "passed";
    }
};

constexpr bool count_reproduction(bool reported, bool distinct, bool matched_failure) {
    return reported && distinct && matched_failure;
}
} // namespace cx::feedback
