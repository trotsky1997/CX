// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "inputs.hpp"

namespace cx {
// Use the same working directory as preprocessing. Capture explicit include
// roots and the physical source parent; project-local roots are already
// protected by Inputs' basename lookup guards.
inline std::set<Path> named_lookup_directories(const Path &source, const Path &cwd,
                                               const Strings &args) {
    std::set<Path> directories{(cwd / source).parent_path().lexically_normal()};
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto &arg = args[i];
        for (std::string_view flag : {"-I", "-isystem", "-iquote", "-idirafter"}) {
            if (arg == flag) {
                if (i + 1 < args.size())
                    directories.insert((cwd / path(args[++i])).lexically_normal());
                break;
            }
            if (arg.starts_with(flag) && arg.size() > flag.size() && arg != "-I-") {
                directories.insert((cwd / path(arg.substr(flag.size()))).lexically_normal());
                break;
            }
        }
    }
    return directories;
}

class NamedLookupScopes {
    std::map<std::set<Path>, InputSearchObservation> observations;
public:
    // Preparation is serial before parallel scans. Reuse observations only
    // within this Group, never across invocations.
    const InputSearchObservation &observe(const Path &project, const Path &source,
                                          const Path &cwd, const Strings &args) {
        auto directories = named_lookup_directories(source, cwd, args);
        auto [entry, inserted] = observations.try_emplace(directories);
        if (inserted) entry->second = observe_include_directories(project, directories);
        return entry->second;
    }
};
} // namespace cx
