// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_native_file_delivery.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using cx::Path;
using cx::Json;
using namespace cx::cps;

struct TemporaryDirectory {
    fs::path path;
    TemporaryDirectory() {
        const auto base = fs::temp_directory_path();
        for (unsigned i = 0; i < 10000; ++i) {
            auto candidate = base / ("cx-cps-file-set-test-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                path = fs::absolute(candidate);
                return;
            }
            if (ec && ec != std::errc::file_exists) throw std::system_error(ec);
        }
        throw std::runtime_error("Cannot create temporary directory");
    }
    ~TemporaryDirectory() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_file(const fs::path& path, const char* contents) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << contents;
    out.close();
    if (!out) throw std::runtime_error("Cannot write test file");
}
} // namespace

int main() {
    TemporaryDirectory temp;
    const auto root = temp.path / "project";
    const auto prefix = temp.path / "install";
    write_file(root / "include" / "api.hpp", "#pragma once\n");
    write_file(root / "generated" / "version.hpp", "#define API_VERSION 1\n");
    write_file(root / "data" / "schema.json", "{}\n");
    write_file(root / "include" / "private.hpp", "private\n");

    NativeFileSetInput input{"Example", root, prefix, {
        {"include/api.hpp", "include/example/api.hpp", "core", NativePublicFileKind::header, Path{"include"}},
        {"generated/version.hpp", "include/example/version.hpp", "core", NativePublicFileKind::generated, Path{"include"}},
        {"data/schema.json", "share/example/schema.json", "core", NativePublicFileKind::metadata, std::nullopt}
    }};
    auto result = native_file_set_plan(input);
    assert(result);
    const auto& plan = *result;
    assert(plan.package == "Example");
    assert(plan.prefix == prefix);
    assert(plan.copies.size() == 3);
    assert(plan.copies[0].source == root / "include/api.hpp");
    assert(plan.copies[0].destination == Path{"include/example/api.hpp"});
    assert(plan.copies[1].kind == NativePublicFileKind::generated);
    assert(plan.copies[2].package == "Example");
    assert(plan.component_usage["core"]["includes"] == Json::array({"@prefix@/include"}));
    assert(!fs::exists(prefix));

    auto dotted=input;
    dotted.source_root=root / ".";
    dotted.files[0].include_directory=Path("include") / ".";
    const auto relative_root=native_file_set_plan(dotted);
    assert(relative_root && relative_root->copies[0].source==plan.copies[0].source);
    assert(relative_root->component_usage==plan.component_usage);
    auto duplicate = input;
    duplicate.files.push_back(duplicate.files.front());
    assert(!native_file_set_plan(duplicate));
    auto traversal = input;
    traversal.files[0].destination = "../escape.hpp";
    assert(!native_file_set_plan(traversal));
    auto outside = input;
    outside.files[0].source = temp.path / "outside.hpp";
    write_file(outside.files[0].source, "outside\n");
    auto outside_result = native_file_set_plan(outside);
    assert(!outside_result && outside_result.error().code == "source_escape");
    assert(outside_result.error().message.find(temp.path.generic_string()) == std::string::npos);
    auto missing = input;
    missing.files[1].source = "generated/missing.hpp";
    auto missing_leaf = native_file_set_plan(missing);
    assert(!missing_leaf && missing_leaf.error().code == "source_status");
    assert(missing_leaf.error().message.find("generated/missing.hpp") != std::string::npos);
    assert(missing_leaf.error().message.find(root.generic_string()) == std::string::npos);
    missing.files[1].source = "generated/absent-parent/missing.hpp";
    auto missing_parent = native_file_set_plan(missing);
    assert(!missing_parent && missing_parent.error().code == "source_status");
    assert(missing_parent.error().message.find("generated/absent-parent/missing.hpp") != std::string::npos);
    assert(missing_parent.error().message.find(root.generic_string()) == std::string::npos);
    missing.files[1].source = root / "generated" / "absolute-missing.hpp";
    auto absolute_declared = native_file_set_plan(missing);
    assert(!absolute_declared && absolute_declared.error().code == "source_status");
    assert(absolute_declared.error().message.find("generated/absolute-missing.hpp") != std::string::npos);
    assert(absolute_declared.error().message.find(root.generic_string()) == std::string::npos);
    assert(!fs::exists(prefix));
    auto wrong_include = input;
    wrong_include.files[0].include_directory = Path{"lib"};
    assert(!native_file_set_plan(wrong_include));

    // Windows installations may lack permission to create symlinks.
    std::error_code ec;
    fs::create_symlink(temp.path / "outside.hpp", root / "include" / "link.hpp", ec);
    if (!ec) {
        auto linked = input;
        linked.files[0].source = "include/link.hpp";
        auto linked_result = native_file_set_plan(linked);
        assert(!linked_result && linked_result.error().code == "source_symlink");
        assert(linked_result.error().message.find(temp.path.generic_string()) == std::string::npos);
        assert(linked_result.error().message.find("outside.hpp") == std::string::npos);
    }
}
