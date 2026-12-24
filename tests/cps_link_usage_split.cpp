// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_link_usage_split.hpp"

#include <iostream>
#include <stdexcept>

namespace {

using namespace cx;
using namespace cx::cps;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Package make_package(Json components) {
    Package package;
    package.name = "Test";
    package.version = "1.0";
    package.components = std::move(components);
    package.default_components = {"root"};
    return package;
}

void partition_and_order() {
    auto package = make_package(Json{
        {"root", {{"type", "interface"},
                  {"requires", {"public"}},
                  {"compile_requires", {"headers"}},
                  {"link_requires", {"private"}},
                  {"compile_flags", {{"cpp", {"-DROOT"}}}},
                  {"link_flags", {"-root", "-repeat", "-repeat"}}}},
        {"public", {{"type", "interface"},
                    {"requires", {"shared"}},
                    {"compile_flags", {{"cpp", {"-DPUBLIC"}}}},
                    {"link_flags", {"-public"}}}},
        {"headers", {{"type", "interface"},
                     {"compile_flags", {{"cpp", {"-DHEADERS"}}}},
                     {"link_flags", {"-headers"}}}},
        {"private", {{"type", "interface"},
                     {"requires", {"shared", "hidden"}},
                     {"compile_flags", {{"cpp", {"-DPRIVATE"}}}},
                     {"link_flags", {"-private", "-repeat"}}}},
        {"shared", {{"type", "interface"},
                    {"compile_flags", {{"cpp", {"-DSHARED"}}}},
                    {"link_flags", {"-shared"}}}},
        {"hidden", {{"type", "interface"},
                    {"compile_flags", {{"cpp", {"-DHIDDEN"}}}},
                    {"link_flags", {"-hidden"}}}}
    });
    std::vector<Package> packages{package};
    auto resolved = resolve(packages, {"Test:root"});
    require(bool(resolved), "resolution failed");
    auto split = split_link_usage(packages, *resolved);
    require(bool(split), "partition failed");
    require(split->ordered_usage.compile_flags == resolved->usage.compile_flags, "compile order differs from resolver");
    require(split->ordered_usage.link_flags == resolved->usage.link_flags, "link order differs from resolver");
    require(split->ordered_usage.link_libraries == resolved->usage.link_libraries, "library order differs from resolver");
    require(split->public_usage.compile_flags == Strings{"-DROOT", "-DPUBLIC", "-DHEADERS", "-DSHARED"},
            "public compile flags differ");
    require(split->private_usage.compile_flags.empty(), "private compile flags leaked");
    require(split->public_usage.link_flags == Strings{"-root", "-repeat", "-repeat", "-public", "-shared"},
            "public link flags differ");
    require(split->private_usage.link_flags == Strings{"-private", "-repeat", "-hidden"},
            "private link flags differ");
    require(split->entries.size() == resolved->selected.size(), "selected entries lost");
    bool found_headers = false;
    bool found_hidden = false;
    for (const auto& entry : split->entries) {
        if (entry.name == "Test:headers") {
            found_headers = true;
            require(entry.compile && !entry.link && entry.usage.link_flags.empty(), "compile-only mode lost");
        }
        if (entry.name == "Test:hidden") {
            found_hidden = true;
            require(!entry.compile && entry.link && entry.usage.compile_flags.empty(), "link-only mode lost");
        }
    }
    require(found_headers && found_hidden, "expected selected entries missing");
    auto direct = resolve_link_usage_split(packages, {"Test:root"});
    require(bool(direct) && direct->ordered_usage.link_flags == split->ordered_usage.link_flags,
            "direct resolution differs");
}

void errors_and_empty_roots() {
    std::vector<Package> packages{make_package(Json{
        {"root", {{"type", "interface"}, {"requires", {"missing"}}}}
    })};
    auto failed = resolve_link_usage_split(packages, {"Test:root"});
    require(!failed && !failed.error().code.empty(), "missing dependency accepted");
    auto empty = resolve_link_usage_split(packages, {});
    require(bool(empty) && empty->entries.empty(), "empty roots should produce empty usage");
    Resolution malformed;
    malformed.selected = Json::object();
    require(!split_link_usage(packages, malformed), "non-array selection accepted");
    malformed.selected = Json::array({Json::object()});
    require(!split_link_usage(packages, malformed), "incomplete selection accepted");
}

void runtime_only() {
    auto package = make_package(Json{
        {"root", {{"type", "interface"}, {"dyld_requires", {"runtime"}}}},
        {"runtime", {{"type", "interface"},
                     {"compile_flags", {{"cpp", {"-DRUNTIME"}}}},
                     {"link_flags", {"-runtime"}}}}
    });
    auto split = resolve_link_usage_split({package}, {"Test:root"});
    require(bool(split), "runtime resolution failed");
    require(split->entries.size() == 2, "runtime entry missing");
    const auto& entry = split->entries[1];
    require(entry.name == "Test:runtime" && entry.runtime && !entry.compile && !entry.link,
            "runtime-only mode lost");
    require(split->ordered_usage.compile_flags.empty() && split->ordered_usage.link_flags.empty(),
            "runtime-only usage leaked");
}

} // namespace

int main() {
    try {
        partition_and_order();
        errors_and_empty_roots();
        runtime_only();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
