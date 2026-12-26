// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cx::cli {
struct PathRoute { std::string_view group, leaf, handler; };
// Public paths bind to implementation handlers; handler keys are never public commands.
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
    {"toolchain","install","sdk-install"},
    {"toolchain","verify","sdk-verify"},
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
#if defined(CX_WITH_TENSOR)
    {"tool","tensor","tensor"},
#endif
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
inline bool is_primary(std::string_view token) {
    return std::find(std::begin(primary),std::end(primary),token)!=std::end(primary);
}
inline std::vector<std::string> canonical_path(std::string_view handler) {
    for(const auto& route:paths)if(route.handler==handler)
        return {std::string(route.group),std::string(route.leaf)};
    return {std::string(handler)};
}
inline std::string canonical_command(std::string_view handler) {
    const auto path=canonical_path(handler);
    return path.size()==1?path.front():path.front()+" "+path.back();
}
inline bool group_owns_handler(std::string_view group,std::string_view handler) {
    return std::any_of(std::begin(paths),std::end(paths),[&](const auto& p){
        return p.group==group && p.handler==handler;
    });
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
        args[1] = route.handler;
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
