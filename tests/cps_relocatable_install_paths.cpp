// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_relocatable_install_paths.hpp"

#include <cassert>
#include <string>

using namespace cx::cps;

int main() {
    const Path prefix = Path("/opt/example");
    auto header = prefix_relative_path(prefix, Path("/opt/example/include/example/api.hpp"));
    assert(header && *header == "@prefix@/include/example/api.hpp");

    auto root = prefix_relative_path(prefix, prefix);
    assert(root && *root == "@prefix@");

    auto outside = prefix_relative_path(prefix, Path("/opt/other/libexample.so"));
    assert(!outside && outside.error().code == "path-outside-prefix");

    Usage usage;
    usage.includes = {"/opt/example/include", "include/extra"};
    usage.runtime_files = {"/opt/example/bin/example.dll"};
    usage.link_libraries = {"example"};
    usage.compile_flags = {"-Wall"};
    auto relocated = relocatable_usage(prefix, usage);
    assert(relocated);
    assert(relocated->includes.size() == 2);
    assert(relocated->includes[0] == "@prefix@/include");
    assert(relocated->includes[1] == "include/extra");
    assert(relocated->runtime_files[0] == "@prefix@/bin/example.dll");
    assert(relocated->link_libraries[0] == "example");
    assert(relocated->compile_flags[0] == "-Wall");

    Usage invalid = usage;
    invalid.runtime_files = {"/outside/example.dll"};
    auto rejected = relocatable_usage(prefix, invalid);
    assert(!rejected && rejected.error().code == "path-outside-prefix");
}
