// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_paths.hpp"
#include <cassert>
#include <set>
#include <utility>

int main() {
    using cx::cli::resolve_path;
    std::set<std::pair<std::string_view,std::string_view>> seen;
    for (const auto &route : cx::cli::paths) {
        assert(seen.emplace(route.group, route.leaf).second);
        std::vector<std::string> argv{"cx", std::string(route.group),
            std::string(route.leaf), "--json", "--", "pkg", "info", "--help"};
        assert(resolve_path(argv) == &route);
        assert(cx::cli::canonical_path(route.handler)==std::vector<std::string>({std::string(route.group),std::string(route.leaf)}));
        assert((argv == std::vector<std::string>{"cx", std::string(route.handler),
            "--json", "--", "pkg", "info", "--help"}));
    }
    for (const auto &route : cx::cli::paths) {
        std::vector<std::string> argv{"cx", std::string(route.group),
            "--json", std::string(route.leaf), "--", "--json"};
        assert(resolve_path(argv) == &route);
        assert((argv == std::vector<std::string>{"cx", std::string(route.handler),
            "--json", "--", "--json"}));
        assert(cx::cli::group_usage(route.group).find("  " + std::string(route.leaf) + "\n")
               != std::string::npos);
    }
    assert(cx::cli::primary_usage().find("  sync\n") != std::string::npos);
    assert(cx::cli::primary_usage().find("  pkg\n") != std::string::npos);
    assert(!cx::cli::is_primary("dev") && !cx::cli::is_primary("inspect"));
    assert(cx::cli::is_group("dev") && cx::cli::is_group("inspect"));
    assert(cx::cli::canonical_command("info")=="pkg info");
    assert(cx::cli::canonical_command("sdk-install")=="toolchain install");
    assert(cx::cli::group_owns_handler("project","config") && !cx::cli::group_owns_handler("pkg","config"));
    std::vector<std::string> bounded(4097,"a");assert(cx::cli::argument_budget(bounded));
    bounded.emplace_back("b");assert(!cx::cli::argument_budget(bounded));
    bounded={"cx","run","--",std::string(1024*1024+1,'x')};assert(cx::cli::argument_budget(bounded));
    bounded={"cx","run",std::string(1024*1024+1,'x')};assert(!cx::cli::argument_budget(bounded));
    for (auto argv : {std::vector<std::string>{"cx","run","--","pkg","info"},
                      std::vector<std::string>{"cx","toolchain"},
                      std::vector<std::string>{"cx","inspect","unknown"},
                      std::vector<std::string>{"cx","config","--","schema"},
                      std::vector<std::string>{"cx","pkg","--","info"}}) {
        const auto before = argv;
        assert(resolve_path(argv) == nullptr && argv == before);
    }
}
