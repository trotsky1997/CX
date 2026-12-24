// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

using namespace cx::cps;

namespace {

void write_file(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary);
    out << contents;
    assert(static_cast<bool>(out));
}

} // namespace

int main() {
    const auto root = std::filesystem::temp_directory_path() / "cx-cps-load-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root);
    const auto base = root / "sample.cps";
    write_file(base, R"({"name":"sample","version":"1.0","components":{}})");
    write_file(root / "sample-extra.cps", R"({"components":{"extra":{}}})");
    write_file(root / "sample@debug.cps", R"({"configurations":["debug"]})");
    write_file(root / "unrelated.cps", "not json");

    auto loaded = load_package(base);
    assert(loaded);
    assert(loaded->name == "sample");

    Limits tiny;
    tiny.max_bytes = 8;
    auto too_large = load_package(base, tiny);
    assert(!too_large);
    assert(too_large.error().code == "limit");

    std::filesystem::remove_all(root, ec);
}
