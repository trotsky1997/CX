// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_token_routes.hpp"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cx::cli {
inline bool is_group(std::string_view token) {
    return token_is_group(token.data(),token.size());
}
inline bool is_primary(std::string_view token) {
    return token_is_primary(token.data(),token.size());
}
inline std::vector<std::string> canonical_path(std::string_view handler) {
    if (const auto* route=token_find_handler(handler.data(),handler.size()))
        return {std::string(route->group),std::string(route->leaf)};
    // Preserve one owned component, including an empty handler.
    std::vector<std::string> path;
    path.push_back(handler.empty()?std::string{}:std::string(handler.data(),handler.size()));
    return path;
}
inline std::string canonical_command(std::string_view handler) {
    const auto path=canonical_path(handler);
    return path.size()==1?path.front():path.front()+" "+path.back();
}
inline bool group_owns_handler(std::string_view group,std::string_view handler) {
    return token_group_owns_handler(group.data(),group.size(),handler.data(),handler.size());
}
inline bool argument_budget(const std::vector<std::string>& args) {
    constexpr std::size_t maxTokens=4096,maxBytes=1024*1024;
    std::size_t count=0,bytes=0;
    for(auto it=args.begin()+1;it!=args.end() && *it!="--";++it) {
        if(++count>maxTokens || it->size()>maxBytes-bytes)return false;
        bytes+=it->size();
    }
    return true;
}
inline bool output_flag(std::string_view token) {
    return token_output_flag(token.data(),token.size());
}
// A declared path can contain an interposed global JSON selector. No other
// flags are consumed; in particular -- and option values are not searched.
inline const PathRoute *resolve_path(std::vector<std::string> &args) {
    if (args.size() < 3) return nullptr;
    size_t leaf = 2;
    while (leaf < args.size() && output_flag(std::string_view(args[leaf].data(),args[leaf].size()))) ++leaf;
    if (leaf == args.size()) return nullptr;
    if (const auto* route=token_find_route(args[1].data(),args[1].size(),args[leaf].data(),args[leaf].size())) {
        args[1] = route->handler;
        args.erase(args.begin() + leaf);
        return route;
    }
    return nullptr;
}
inline std::string group_usage(std::string_view group) {
    std::string out = "cx ";
    if(!group.empty())out.append(group.data(),group.size());
    out += " <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n";
    for (const auto &path : paths)
        if (path.group == group)
            out += "  " + std::string(path.leaf) + "\n";
    return out;
}
inline std::string primary_usage() {
    std::string out = "CX | Build and run modern C++ projects from cx.toml\n\n"
                      "cx [OPTIONS] SUBCOMMAND\n\nOPTIONS\n"
                      "  -h, --help\n  --version\n  --json\n  -C, --directory PATH (global prefix)\n  --manifest-path PATH (project config/metadata/build/run/check/test/lock/sync)\n\nCOMMANDS\n";
    for (const auto name : primary) {
        out += "  " + std::string(name.text) + "\n";
    }
    out += "\nGROUPS\n";
    for (const auto name : groups) out += "  " + std::string(name.text) + "\n";
    return out + "\nUse cx help <group> or cx help --all for full discovery.\nMachine catalog: cx --help --json\n"
                 "Try: cx new aurora | cx run --offline | cx project plan --json\n";
}
inline std::string path_usage(std::string usage, const PathRoute *route) {
    if (!route) return usage;
    const std::string old = "\ncx " + std::string(route->handler) + " [OPTIONS]";
    const auto at = usage.find(old);
    if (at != std::string::npos)
        usage.replace(at, old.size(), "\ncx " + std::string(route->group) +
                      " " + std::string(route->leaf) + " [OPTIONS]");
    return usage;
}
} // namespace cx::cli
