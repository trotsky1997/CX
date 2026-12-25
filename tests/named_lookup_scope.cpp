// SPDX-License-Identifier: Apache-2.0
#include "named_lookup_scope.hpp"
#include <cassert>
#include <fstream>

int main(int argc, char** argv) {
    using namespace cx;
    assert(argc == 2);
    const Path arena = fs::absolute(path(argv[1])).lexically_normal();
    const auto project = arena / "project", cwd = project / ".cx" / "build";
    const auto external = arena / "external";
    const auto generated = cwd / "generated";
    fs::create_directories(project / "src");
    fs::create_directories(external);
    fs::create_directories(generated);
    fs::create_directories(project / "include");
    const auto source = project / "src" / "main.cpp";
    Strings args{"-I", u8(project / "include"), "-isystem" + u8(external),
                 "-iquote", "generated", "-idirafter", u8(external), "-DTEST"};
    auto dirs = named_lookup_directories(source, cwd, args);
    assert((dirs == std::set<Path>{project / "src", project / "include", external, generated}));
    NamedLookupScopes scopes;
    const auto& first = scopes.observe(project, source, cwd, args);
    assert(first.roots.contains(u8(external)) && first.roots.contains(u8(generated)));
    assert(!first.roots.contains(u8(project / "src")) && !first.roots.contains(u8(project / "include")));
    assert(first.matches());
    assert(&first == &scopes.observe(project, source, cwd, args));
    // Real external filesystem change: a newly available lookup candidate.
    std::ofstream(external / "newly-available.hpp") << "// local fixture\n";
    assert(!first.matches());
    NamedLookupScopes next_build;
    const auto& next = next_build.observe(project, source, cwd, args);
    assert(next.matches());
    assert(next.roots == first.roots);
}
