// SPDX-License-Identifier: Apache-2.0
#include "catalog_metadata_input.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using namespace cx::upstream_native;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct TempDirectory {
    fs::path path;
    TempDirectory() {
        std::random_device random;
        for (int i = 0; i < 100; ++i) {
            auto candidate = fs::temp_directory_path() /
                ("cx-metadata-test-" + std::to_string(random()));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                path = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("cannot create temporary directory");
    }
    ~TempDirectory() {
        std::error_code ec;
        if (!path.empty()) fs::remove_all(path, ec);
    }
};

void write_file(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    require(static_cast<bool>(out), "cannot write test fixture");
}

// A single stored DEFLATE block inside a gzip member.
std::string gzip_sample(const std::string& data) {
    require(data.size() <= 65535, "fixture too large");
    std::string out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff", 10);
    const auto put = [&](std::uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i) {
            out.push_back(static_cast<char>(value & 255));
            value >>= 8;
        }
    };
    put(1, 1);
    const auto length = static_cast<std::uint32_t>(data.size());
    put(length, 2);
    put((~length) & 0xffffu, 2);
    out += data;
    std::uint32_t crc = 0xffffffffu;
    for (unsigned char c : data) {
        crc ^= c;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    put(crc ^ 0xffffffffu, 4);
    put(length, 4);
    return out;
}

template<class F> void expect_failure(F&& fn) {
    try { fn(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("expected metadata read failure");
}
} // namespace

int main() {
    TempDirectory temp;
    const auto plain = temp.path / "plain.json";
    const auto yaml = temp.path / "manifest.yaml";
    const auto compressed = temp.path / "repodata.json.gz";
    const std::string json = R"({"packages":{"example":{"version":"1"}}})";
    const std::string yml = "PackageName: Example\nPackageVersion: 1\n";
    const auto gz = gzip_sample(json);
    write_file(plain, json);
    write_file(yaml, yml);
    write_file(compressed, gz);

    auto a = read_catalog_metadata(plain, "sub/plain.json");
    require(a.logical_name == "sub/plain.json" && a.bytes == json, "plain input");
    auto b = read_catalog_metadata(yaml, "manifest.yaml");
    require(b.logical_name == "manifest.yaml" && b.bytes == yml, "yaml input");
    auto c = read_catalog_metadata(compressed, "linux-64/repodata.json.gz");
    require(c.logical_name == "linux-64/repodata.json" && c.bytes == json, "gzip input");

    Bounds bounds;
    bounds.max_shard_bytes = gz.size();
    bounds.max_expanded_bytes = json.size();
    require(read_catalog_metadata(compressed, "repodata.json.gz", bounds).bytes == json,
            "inclusive gzip limits");
    --bounds.max_shard_bytes;
    expect_failure([&] { read_catalog_metadata(compressed, "repodata.json.gz", bounds); });
    ++bounds.max_shard_bytes;
    --bounds.max_expanded_bytes;
    expect_failure([&] { read_catalog_metadata(compressed, "repodata.json.gz", bounds); });
    expect_failure([&] { read_catalog_metadata(plain, "plain.json", bounds); });
    bounds.max_expanded_bytes = json.size();
    require(read_catalog_metadata(plain, "plain.json", bounds).bytes == json,
            "inclusive plain limits");
    write_file(compressed, "invalid gzip");
    expect_failure([&] { read_catalog_metadata(compressed, "repodata.json.gz"); });
    expect_failure([&] { read_catalog_metadata(temp.path / "missing", "missing.json"); });
    expect_failure([&] { read_catalog_metadata(temp.path, "directory.json"); });
}
