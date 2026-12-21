// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "xmake_lua.hpp"

namespace cx::migration::xmake {
struct Declaration {
    string name;
    Strings args;
    Json attrs;
    Location at;
    Path dir;
};
using Declarations = std::vector<std::shared_ptr<const Declaration>>;
struct Scope {
    string name;
    Location at;
    Declarations rules;
};
struct Requirement {
    string name, version;
    bool optional = false;
    Location at;
};
struct RunTask {
    Location at;
    std::vector<std::pair<string, Location>> commands;
};
struct Project final : Evaluator {
    string profile, mode, plat, arch, host_name;
    Path dir;
    std::map<Path, Node> programs;
    std::set<Path> active;
    std::map<Path, Path> generated_dirs;
    Path mapped(const Path &) const;
    std::map<string, Scope> targets, options;
    std::map<string, Requirement> packages;
    std::map<string, Value> config;
    Declarations defaults;
    std::map<string, RunTask> tasks;
    RunTask *task = nullptr;
    Scope *current = nullptr;
    bool in_option = false;
    Strings target_order;
    explicit Project(Context &, string);
    Graph run();
    void include(const Path &, const Location &);
    Value builtin(const string &, const Values &, const Location &) override;
    void declare(const string &, const Values &, const Location &);
    void requirement(const Declaration &);
    bool has_package(const string &, const Location &) const;
    Json data(const Value &, const Location &, unsigned depth = 0);
    string expand(const string &, const Location &);
    Strings paths(const Path &, const string &, const Location &, bool directory = false);
    void configure(const string &, const Declarations &);
    Graph lower_graph();
    Context &context() { return ctx; }
};
Strings list(const Json &, const Location &);
void fields(const Json &, const std::set<string> &, const Location &);
bool flag(const Json &, const string &, const Location &, bool fallback = false);
string scalar(const Json &, const string &, const Location &, const string &fallback = {});
bool identifier(const string &);
} // namespace cx::migration::xmake
