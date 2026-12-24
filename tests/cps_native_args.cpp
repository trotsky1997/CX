// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <string>

int main() {
    using cx::cps::Usage;
    using cx::cps::native_arguments;

    Usage usage;
    usage.includes = {"C:/SDK/include files", "include"};
    usage.definitions = {"NAME=value with spaces", "EMPTY="};
    usage.embeds = {"assets with spaces"};
    usage.compile_flags = {"-Wall", "-Wextra"};
    usage.link_libraries = {"C:/Program Files/SDK/lib/thing.lib", "m"};
    usage.link_flags = {"-Wl,--as-needed", "-pthread"};
    usage.runtime_files = {"C:/Program Files/SDK/bin/runtime.dll"};
    usage.tools = {"C:/Tool Chain/bin/compiler.exe"};
    usage.module_metadata = {"module=alpha", "partition=core"};

    auto result = native_arguments(usage, "gnu");
    assert(result.has_value());
    const auto& json = *result;
    assert(json.at("compile").at(0) == "-IC:/SDK/include files");
    assert(json.at("compile").at(2) == "-DNAME=value with spaces");
    assert(json.at("compile").at(3) == "-DEMPTY=");
    assert(json.at("compile").at(4) == "-fembed-dir=assets with spaces");
    assert(json.at("link").at(0) == "C:/Program Files/SDK/lib/thing.lib");
    assert(json.at("link").at(1) == "-lm");
    assert(json.at("link").at(2) == "-Wl,--as-needed");
    assert(json.at("runtimeFiles").at(0) == "C:/Program Files/SDK/bin/runtime.dll");
    assert(json.at("tools").at(0) == "C:/Tool Chain/bin/compiler.exe");
    assert(json.at("moduleMetadata").at(1) == "partition=core");

    auto windows = native_arguments(usage, "msvc");
    assert(windows.has_value());
    assert(windows->at("compile").at(0) == "/IC:/SDK/include files");
    assert(windows->at("compile").at(2) == "/DNAME=value with spaces");
    assert(windows->at("link").at(0) == "C:/Program Files/SDK/lib/thing.lib");
    assert(windows->at("link").at(1) == "m.lib");

    Usage unsupported;
    unsupported.compile_features = {"cxx_modules"};
    auto rejected = native_arguments(unsupported, "clang");
    assert(!rejected.has_value());
    return 0;
}
