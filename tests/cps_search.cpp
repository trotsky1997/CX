// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
namespace fs = std::filesystem;

struct Fixture {
    fs::path root = fs::temp_directory_path() /
        ("cx-cps-search-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() { fs::create_directories(root); }
    ~Fixture() { std::error_code ec; fs::remove_all(root, ec); }
    fs::path file(const fs::path& relative) {
        const auto p = root / relative;
        fs::create_directories(p.parent_path());
        std::ofstream(p) << "{}\n";
        return p;
    }
};
}

int main() {
    using namespace cx::cps;
    Fixture f;
    f.file("env/Alpha/1.0/cps/Alpha.cps");
    f.file("env/Alpha/2.0/cps/alpha.cps");
    f.file("prefix/lib/cps/Alpha/Alpha.cps");
    f.file("prefix/lib/cps/Alpha/not-a-package.txt");
    SearchOptions options;
    options.environment_paths.emplace_back(f.root / "env");
    options.prefixes.emplace_back(f.root / "prefix");
    auto found = find_candidates("Alpha", options);
    assert(found);
    assert(found->size() == 3);
    assert(found->at(0) == Path(f.root / "env/Alpha/1.0/cps/Alpha.cps"));
    assert(found->at(1) == Path(f.root / "env/Alpha/2.0/cps/alpha.cps"));
    assert(found->at(2) == Path(f.root / "prefix/lib/cps/Alpha/Alpha.cps"));

    auto invalid = find_candidates("../Alpha", options);
    assert(!invalid && invalid.error().code == "invalid_name");

    SearchOptions bounded = options;
    Limits limits;
    limits.max_packages = 1;
    auto overflow = find_candidates("Alpha", bounded, limits);
    assert(!overflow && overflow.error().code == "limit_exceeded");
    return 0;
}
