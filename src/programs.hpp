#pragma once
#include "cx.hpp"

namespace cx {
struct Program {
    string name;
    Path file;
    bool example = false, implicit = false;
    Json data(const Path &root) const;
    string product(const string &package) const;
};

// The listing, compiler and watch paths share one selection rule. Program
// entries are never included as support translation units in a sibling binary.
struct Programs {
    std::map<string, Program> binaries, examples;
    std::set<Path> files;
    string preferred;
    Programs(const Path &root, const Json &cfg, bool include_examples);
    Program select(const string &name, bool example) const;
};

int list_programs(const Options &options);
} // namespace cx
