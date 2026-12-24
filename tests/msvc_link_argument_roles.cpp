// SPDX-License-Identifier: Apache-2.0
#include "msvc_link_argument_roles.hpp"

#include <cassert>
#include <string>
#include <vector>

namespace {
using namespace cx::msvc;
using Role = LinkArgumentRole;

void joined_and_separate_arguments() {
    const std::vector<std::string> argv = {
        "/OuT:C:\\build dir\\app.exe", "-LIBPATH", "C:\\sdk lib",
        "main.obj", "Kernel32.LIB", "/DEBUG:FULL", "/PDB", "app.pdb",
        "/DEFAULTLIB:runtime.lib", "/MACHINE:X64", "/MDd", "/DEF:exports.def",
        "/IMPLIB", "app.lib", "/unknown:thing.lib", "extra.res"
    };
    const auto roles = classify_msvc_link_arguments(argv);
    const std::vector<Role> expected = {
        Role::output, Role::search_path, Role::dependency, Role::library,
        Role::debug_pdb, Role::debug_pdb, Role::library, Role::machine_runtime,
        Role::machine_runtime, Role::dependency, Role::output, Role::other,
        Role::dependency
    };
    assert(roles.size() == expected.size());
    std::vector<std::string> reconstructed;
    for (std::size_t i = 0; i < roles.size(); ++i) {
        assert(roles[i].role == expected[i]);
        assert(roles[i].index == reconstructed.size());
        assert(!roles[i].missing_value);
        reconstructed.insert(reconstructed.end(), roles[i].spelling.begin(), roles[i].spelling.end());
    }
    assert(reconstructed == argv);
    assert(roles[0].value == "C:\\build dir\\app.exe");
    assert(roles[1].value == "C:\\sdk lib");
    assert(roles[5].value == "app.pdb");
}

void optional_and_missing_values() {
    const auto roles = classify_msvc_link_arguments(std::vector<std::string>{
        "/NODEFAULTLIB", "a.lib", "/WHOLEARCHIVE:b.lib", "/MAP", "x.obj", "/OUT:"
    });
    assert(roles.size() == 6);
    assert(roles[0].role == Role::library && roles[0].value.empty());
    assert(roles[1].role == Role::library && roles[1].value == "a.lib");
    assert(roles[2].value == "b.lib");
    assert(roles[3].role == Role::output);
    assert(roles[4].role == Role::dependency);
    assert(roles[5].missing_value);
}

void response_fixture() {
    const auto roles = classify_msvc_link_response(
        "\"/OUT:C:\\build dir\\app.exe\" /LIBPATH:\"C:\\sdk lib\" "
        "\"C:\\obj dir\\main.obj\" user32.lib /PDB:app.pdb /MACHINE:X86");
    assert(roles.size() == 6);
    assert(roles[0].role == Role::output && roles[0].value == "C:\\build dir\\app.exe");
    assert(roles[1].role == Role::search_path && roles[1].value == "C:\\sdk lib");
    assert(roles[2].role == Role::dependency);
    assert(roles[3].role == Role::library);
    assert(roles[4].role == Role::debug_pdb);
    assert(roles[5].role == Role::machine_runtime);
}

void opaque_and_absolute_paths() {
    const auto roles = classify_msvc_link_arguments(std::vector<std::string>{
        "/tmp/a.obj", "C:\\lib\\a.lib", "/unknown:example.lib", "@nested.rsp", "", "/PDBALTPATH:%_PDB%"
    });
    assert(roles.size() == 6);
    assert(roles[0].role == Role::dependency);
    assert(roles[1].role == Role::library);
    assert(roles[2].role == Role::other);
    assert(roles[3].role == Role::other);
    assert(roles[4].role == Role::other);
    assert(roles[5].role == Role::debug_pdb && roles[5].value == "%_PDB%");
}

} // namespace

int main() {
    joined_and_separate_arguments();
    optional_and_missing_values();
    response_fixture();
    opaque_and_absolute_paths();
}
