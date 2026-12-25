// SPDX-License-Identifier: Apache-2.0
#include "cps_installed_component_query.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace cx;
using namespace cx::cps;

namespace {
struct Arena {
    Path root;
    Arena() {
        const auto base=fs::temp_directory_path();
        for (int i=0; i<10000; ++i) {
            auto candidate=base/("cx-cps-manifest-path-"+std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate,ec)) { root=candidate; return; }
            if (ec) throw fs::filesystem_error("temporary directory",candidate,ec);
        }
        throw std::runtime_error("temporary directory exhausted");
    }
    ~Arena() { std::error_code ec; fs::remove_all(root,ec); }
};
void put(const Path& path) {
    std::ofstream out(path,std::ios::binary);
    out << R"({"package":"Sample","version":"1.0","files":[{"destination":"include/sample.hpp","component":"Headers","kind":"header"}]})";
    out.close();
    assert(out);
}
void reject(const Path& root,const Path& requested,const char* code) {
    auto result=installed_component_query(root,requested);
    assert(!result && result.error().code==code);
}
}

int main() {
    Arena arena;
    const auto prefix=arena.root/"installed";
    fs::create_directories(prefix/"lib"/"cps");
    const auto relative=Path("lib/cps/Sample.install.json");
    put(prefix/relative);
    auto report=installed_component_query(prefix,relative,{"Sample",{},"Headers"});
    assert(report && report->at("package")=="Sample");
    assert(report->at("files").at(0).at("destination")=="include/sample.hpp");
    assert(!fs::exists(prefix/"include"/"sample.hpp")); // Metadata query, not artifact access.

    reject(prefix,Path("lib/./cps/Sample.install.json"),"invalid-manifest-path");
    reject(prefix,Path("lib/cps/"),"invalid-manifest-path");
    reject(prefix,Path("foreign:manifest.json"),"invalid-manifest-path");
#ifndef _WIN32
    reject(prefix,Path("lib\\cps\\Sample.install.json"),"invalid-manifest-path");
#endif
    reject(prefix,Path("lib/cps/missing.install.json"),"manifest-read-failed");
    fs::create_directory(prefix/"lib"/"cps"/"directory.install.json");
    reject(prefix,Path("lib/cps/directory.install.json"),"manifest-read-failed");
#ifndef _WIN32
    // Test links point exclusively to the fixture's own regular manifest.
    fs::create_symlink(prefix/relative,prefix/"link.install.json");
    reject(prefix,Path("link.install.json"),"invalid-manifest-path");
    fs::create_directory_symlink(prefix/"lib",prefix/"linked");
    reject(prefix,Path("linked/cps/Sample.install.json"),"invalid-manifest-path");
    fs::create_directory_symlink(prefix,arena.root/"linked-prefix");
    reject(arena.root/"linked-prefix",relative,"invalid-manifest-path");
#endif
}
