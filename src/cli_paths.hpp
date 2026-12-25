// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cx::cli {
struct PathRoute { std::string_view group, leaf, legacy; };
// The current flat handlers still own all validation and execution.
inline constexpr PathRoute paths[] = {
    {"backend","wasm","wasm"},
    {"tool","cppfront","cppfront"},
    {"backend","cuda","cuda"},
    {"project","schema","schema"},
    {"pkg","search","search"},
    {"pkg","info","info"},
    {"registry","manage","registry"},
    {"registry","index","index"},
    {"toolchain","show","toolchain"},
    {"toolchain","list","sdk-list"},
    {"toolchain","verify","sdk-verify"},
    {"toolchain","install","sdk-install"},
    {"toolchain","target","target"},
    {"toolchain","capabilities","capabilities"},
    {"toolchain","pin","pin"},
    {"tool","eval","eval"},
    {"pkg","publish","publish"},
    {"project","config","config"},
    {"project","plan","plan"},
    {"pkg","tree","tree"},
    {"pkg","why","why"},
    {"pkg","fetch","fetch"},
    {"pkg","pack","pack"},
    {"inspect","trace","trace"},
    {"evidence","audit","audit"},
    {"inspect","safety","safety"},
    {"inspect","diagnostics","diagnostics"},
    {"evidence","verify","verify"},
    {"evidence","compare","compare"},
    {"evidence","change","change"},
    {"interop","api","api"},
    {"dev","watch","dev"},
    {"dev","debug","debug"},
    {"dev","profile","profile"},
    {"evidence","boundary","boundary"},
    {"evidence","tune","tune"},
    {"dev","bench","bench"},
    {"dev","fuzz","fuzz"},
    {"dev","coverage","coverage"},
    {"evidence","call","call"},
    {"evidence","scenario","scenario"},
    {"inspect","search","ast"},
    {"project","metadata","metadata"},
    {"inspect","graph","graph"},
    {"inspect","ast","inspect"},
    {"inspect","preprocess","expand"},
    {"inspect","query","query"},
    {"inspect","diff","diff"},
    {"ide","lsp","lsp"},
    {"inspect","explain","explain"},
    {"ide","serve","serve"},
    {"ide","mcp","mcp"},
    {"ide","dap","dap"},
    {"ide","tsp","tsp"},
    {"inspect","analyzer","analyzer"},
    {"registry","catalog","catalog"},
    {"backend","msvc","msvc"},
    {"tool","tensor","tensor"},
    {"interop","cps","cps"},
    {"interop","capnp","capnp"},
    {"interop","ipc","ipc"},
    {"ide","protocol","protocol"},
    {"project","patterns","patterns"},
    {"project","generate","generate"},
};
inline constexpr std::string_view primary[] = {
    "new","init","add","remove","update","lock","sync","build","check","run",
    "test","fmt","lint","fix","doc","clean","ci","doctor","repl","migrate",
    "cache","remote","worker"
};
inline constexpr std::string_view groups[] = {
    "pkg","registry","toolchain","project","inspect","dev","ide","backend",
    "interop","tool","evidence"
};
inline bool is_group(std::string_view token) {
    return std::find(std::begin(groups), std::end(groups), token) != std::end(groups);
}
// Return a suggestion, never an executable alias. A group name is handled
// separately so a bare group cannot run its historical default operation.
inline std::string retired_root(std::string_view token) {
    if (token == "show") return "pkg info";
    for (const auto &route : paths)
        if (route.legacy == token)
            return std::string(route.group) + " " + std::string(route.leaf);
    return {};
}
// Project tools dispatch internally by operation ID; a spawned CX process
// always receives the canonical public tokens instead of that private ID.
inline std::vector<std::string> canonical_path(std::string_view operation) {
    for(const auto& r:paths)if(r.legacy==operation)return {std::string(r.group),std::string(r.leaf)};
    return {std::string(operation)};
}
inline bool output_flag(std::string_view token) {
    return token == "--json" || token.starts_with("--json=");
}
// A declared path can contain an interposed global JSON selector. No other
// flags are consumed; in particular -- and option values are not searched.
inline const PathRoute *resolve_path(std::vector<std::string> &args) {
    if (args.size() < 3) return nullptr;
    size_t leaf = 2;
    while (leaf < args.size() && output_flag(args[leaf])) ++leaf;
    if (leaf == args.size()) return nullptr;
    for (const auto &route : paths) {
        if (args[1] != route.group || args[leaf] != route.leaf) continue;
        args[1] = route.legacy;
        args.erase(args.begin() + leaf);
        return &route;
    }
    return nullptr;
}
inline std::string group_usage(std::string_view group) {
    std::string out = "cx " + std::string(group) + " <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n";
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
        out += "  " + std::string(name) + "\n";
    }
    out += "\nGROUPS\n";
    for (const auto name : groups) out += "  " + std::string(name) + "\n";
    return out + "\nUse cx help <group> or cx help --all for full discovery.\nMachine catalog: cx help --format=json-v2\n"
                 "Try: cx new aurora | cx run hello.cpp | cx project plan --json\n";
}
inline std::string path_usage(std::string usage, const PathRoute *route) {
    if (!route) return usage;
    const std::string old = "\ncx " + std::string(route->legacy) + " [OPTIONS]";
    const auto at = usage.find(old);
    if (at != std::string::npos)
        usage.replace(at, old.size(), "\ncx " + std::string(route->group) +
                      " " + std::string(route->leaf) + " [OPTIONS]");
    return usage;
}
} // namespace cx::cli
