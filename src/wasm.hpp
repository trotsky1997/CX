// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
struct WasmBackend {
    string target, triple;
    bool bare = false, component = false, reactor = false;
    Strings compile, link;
    Json identity;
};

bool wasm_target(const string &);
string wasm_pack(const string &);
void wasm_compiler(Compiler &, const string &);
void configure_wasm(Compiler &, const Plan &, const Options &);
void wasm_compile(const Compiler &, Strings &, bool cpp = true);
void wasm_link(const Compiler &, Strings &, bool program = true);
std::pair<Path, Strings> wasm_job(const Path &, const Strings &, const Options &);
void validate_wasm(const Path &pack, const Path &file, const string &target);
int wasm_command(const Options &);
} // namespace cx
