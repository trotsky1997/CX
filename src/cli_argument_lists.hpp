// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace cx::cli {
// The field itself records presence, even for an explicit zero budget or
// an empty argv[0]. Only these run options override interpreter settings.
inline const char* interpreter_override_key(const std::string& flag) {
    if (flag == "--entry") return "entry";
    if (flag == "--cwd") return "cwd";
    if (flag == "--argv") return "argv";
    if (flag == "--argv0") return "argv0";
    if (flag == "--max-steps") return "steps";
    if (flag == "--max-depth") return "depth";
    if (flag == "--max-memory") return "memory";
    if (flag == "--max-objects") return "objects";
    if (flag == "--max-output") return "output";
    return nullptr;
}

// Called after resolving "inspect explain". Only this handler consumes a
// leading "--" as an escape for the warning name. A subsequent separator
// still belongs to the normal passthrough validation in the dispatcher.
inline bool split_command_arguments(std::vector<std::string>& args,
                                    std::vector<std::string>& passthrough) {
    if (args.size() >= 3 && args[1] == "explain") {
        if (args[2] == "--")
            args.erase(args.begin() + 2);
        for (std::size_t i = 2; i < args.size() && args[i] != "--"; ++i)
            if (args[i].starts_with("-W"))
                args[i].erase(0, 1);
    }
    const auto sep = std::find(args.begin(), args.end(), "--");
    if (sep == args.end()) return false;

    // Reserve before transferring any owners. No child argument is
    // interpreted, copied as a C string or rescanned for more separators.
    std::vector<std::string> tail;
    tail.reserve(args.end() - (sep + 1));
    for (auto it = sep + 1; it != args.end(); ++it)
        tail.push_back(std::move(*it));
    args.erase(sep, args.end());
    passthrough.swap(tail);
    return true;
}

inline void sort_distinct_names(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
}

// Publish only after every comma-delimited name is known to be nonempty.
inline bool normalize_wasm_exports(std::vector<std::string>& exports) {
    if (exports.empty()) return true;
    std::vector<std::string> names;
    for (const auto& arg : exports) {
        std::size_t start = 0;
        for (;;) {
            const auto next = arg.find(',', start);
            const auto end = next == std::string::npos ? arg.size() : next;
            if (end == start) return false;
            names.push_back(arg.substr(start, end - start));
            if (next == std::string::npos) break;
            start = next + 1;
        }
    }
    sort_distinct_names(names);
    exports.swap(names);
    return true;
}
} // namespace cx::cli
