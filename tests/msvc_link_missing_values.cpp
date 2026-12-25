// SPDX-License-Identifier: Apache-2.0
#include "msvc_link_argument_roles.hpp"
#include <cassert>

using namespace cx::msvc;
using Role = LinkArgumentRole;

static void preserves(const std::vector<LinkArgument>& roles, const std::vector<std::string>& argv) {
    std::vector<std::string> flattened;
    for (const auto& item : roles) {
        assert(item.index == flattened.size());
        flattened.insert(flattened.end(), item.spelling.begin(), item.spelling.end());
    }
    assert(flattened == argv);
}

int main() {
    const std::vector<std::string> broken{"/OUT", "/DEBUG:FULL", "/PDB:", "-MACHINE:ARM64",
                                           "/LIBPATH", "", "/IMPLIB"};
    auto rows = classify_msvc_link_arguments(broken);
    assert(rows.size() == 6);
    assert(rows[0].role == Role::output && rows[0].missing_value && rows[0].spelling.size() == 1);
    assert(rows[1].role == Role::debug_pdb && rows[1].value == "FULL" && !rows[1].missing_value);
    assert(rows[2].role == Role::debug_pdb && rows[2].missing_value && rows[2].spelling.size() == 1);
    assert(rows[3].role == Role::machine_runtime && rows[3].value == "ARM64");
    assert(rows[4].role == Role::search_path && rows[4].missing_value && rows[4].spelling.size() == 2);
    assert(rows[5].role == Role::output && rows[5].missing_value);
    preserves(rows, broken);

    const std::vector<std::string> valid{"/OUT:", "build dir/app.exe", "/LIBPATH", "/tmp/sdk lib",
                                       "/PDB:/DEBUG", "/MAP", "main.obj", "/DEFAULTLIB", "kernel32.lib"};
    rows = classify_msvc_link_arguments(valid);
    assert(rows.size() == 6);
    assert(rows[0].role == Role::output && rows[0].value == "build dir/app.exe");
    assert(rows[1].role == Role::search_path && rows[1].value == "/tmp/sdk lib");
    assert(rows[2].role == Role::debug_pdb && rows[2].value == "/DEBUG");
    assert(rows[3].role == Role::output && rows[3].value.empty() && !rows[3].missing_value);
    assert(rows[4].role == Role::dependency && rows[4].value == "main.obj");
    assert(rows[5].role == Role::library && rows[5].value == "kernel32.lib");
    for (const auto& row : rows) assert(!row.missing_value);
    preserves(rows, valid);

    rows = classify_msvc_link_response("/OUT /dEbUg:FULL /PDB: /MACHINE:X86 /LIBPATH \"\" kernel32.lib");
    assert(rows.size() == 6 && rows[0].missing_value && rows[2].missing_value && rows[4].missing_value);
    assert(rows[1].role == Role::debug_pdb && rows[3].role == Role::machine_runtime &&
           rows[5].role == Role::library);
    preserves(rows, {"/OUT", "/dEbUg:FULL", "/PDB:", "/MACHINE:X86", "/LIBPATH", "", "kernel32.lib"});
}
