// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "cli_paths.hpp"
#include <optional>

namespace cx::cli {
inline constexpr std::string_view directory_short = "-C";
inline constexpr std::string_view directory_long = "--directory";
inline constexpr std::string_view directory_description =
    "Change working directory before project discovery and command execution (global prefix only)";

// Only leading global tokens are examined. Stop at the first command, SDK
// selector, unsupported option or --. Never inspect leaf option values or
// child argv. Consume exactly one directory, before JSON command rotation.
inline std::optional<string> take_directory(Strings &args, std::optional<string> *manifest = nullptr) {
    std::optional<string> directory;
    size_t i = 1;
    while (i < args.size()) {
        const auto &token = args[i];
        const std::string_view scan(token.data(),token.size());
        if (output_flag(scan)) { ++i; continue; }
        const bool separate = scan == directory_short || scan == directory_long;
        const bool long_attached = scan.starts_with("--directory=");
        const bool short_attached = scan.starts_with(directory_short) &&
                                    scan.size() > directory_short.size();
        if (manifest && (scan == "--manifest-path" || scan.starts_with("--manifest-path="))) {
            if (*manifest) throw Invalid{114,"--manifest-path may be specified only once"};
            const bool separate_manifest = scan == "--manifest-path";
            string value;
            if (separate_manifest) {
                if (i+1 >= args.size() || args[i+1].starts_with('-'))
                    throw Invalid{114,"--manifest-path expects 1 nonempty value"};
                value = args[i+1];
            } else value = token.substr(string("--manifest-path=").size());
            if (value.empty()) throw Invalid{114,"--manifest-path expects 1 nonempty value"};
            *manifest = std::move(value);
            args.erase(args.begin()+i,args.begin()+i+(separate_manifest ? 2 : 1));
            continue;
        }
        if (!separate && !long_attached && !short_attached) break;
        if (directory)
            throw Invalid{114,"--directory may be specified only once"};
        size_t arity = 1;
        string value;
        if (separate) {
            if (i+1 >= args.size() || args[i+1].starts_with('-'))
                throw Invalid{114,"--directory expects 1 nonempty value (attach a path starting with '-')"};
            value = args[i+1];
            arity = 2;
        } else {
            value = token.substr(long_attached ? directory_long.size()+1 : directory_short.size());
        }
        if (value.empty())
            throw Invalid{114,"--directory expects 1 nonempty value"};
        directory = std::move(value);
        args.erase(args.begin()+i,args.begin()+i+arity);
    }
    return directory;
}
inline Json directory_manifest() {
    return {{"name",directory_long},{"names",{directory_short,directory_long}},
            {"scope","global-prefix"},{"type","PATH"},{"arity",1},
            {"required",false},{"repeated",false},{"positional",false},
            {"description",directory_description}};
}
inline void change_directory(const string &directory) {
    std::error_code ec;
    fs::current_path(cx::path(directory),ec);
    if (ec)
        fail("directory", "cannot change directory to " + directory + ": " + ec.message());
}
} // namespace cx::cli
