#pragma once
#include "cx.hpp"
namespace cx {
// A clean audit has no access to the other build's receipts or products.
// The package store remains read-only input, revalidated against cx.lock.
#ifdef _WIN32
inline string windows_trial;
#endif
inline Path artifact_root(const Path &project) {
#ifdef _WIN32
    if (!windows_trial.empty())
        return project / ".cx" / windows_trial;
#endif
    return project / ".cx";
}
inline Path artifact(const Path &project, const string &relative, const string &label) {
#ifdef _WIN32
    if (!windows_trial.empty()) {
        // Keep the working directory depth stable for relative GCC module names.
        if (relative.starts_with("b/"))
            return local(project, ".cx/" + windows_trial + "/" + relative.substr(2), label);
        return local(project, ".cx/" + windows_trial + "/" + relative, label);
    }
#endif
    return local(project, ".cx/" + relative, label);
}
} // namespace cx
