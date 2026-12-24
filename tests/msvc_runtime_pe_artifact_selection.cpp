// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_runtime_integration.hpp"
#include "msvc_runtime_test_files.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

using namespace cx;
using namespace cx::msvc;
using namespace cx::tests::msvc_files;

namespace {
void put16(std::string& bytes, std::size_t offset, std::uint16_t value) {
    bytes.at(offset) = static_cast<char>(value & 0xff);
    bytes.at(offset + 1) = static_cast<char>((value >> 8) & 0xff);
}

void put32(std::string& bytes, std::size_t offset, std::uint32_t value) {
    put16(bytes, offset, static_cast<std::uint16_t>(value));
    put16(bytes, offset + 2, static_cast<std::uint16_t>(value >> 16));
}

void put_string(std::string& bytes, std::size_t offset, std::string_view value) {
    bytes.replace(offset, value.size(), value.data(), value.size());
    bytes.at(offset + value.size()) = '\0';
}

// File-only PE32+ fixture. Nothing in this image is executed. The .idata
// section maps RVA 0x1000 to file offset 0x200.
std::string make_import_image() {
    std::string bytes(0x600, '\0');
    constexpr std::size_t pe = 0x80;
    constexpr std::size_t opt = pe + 24;
    constexpr std::size_t section = opt + 240;
    constexpr std::size_t directories = opt + 112;

    put16(bytes, 0, 0x5a4d);
    put32(bytes, 0x3c, pe);
    put32(bytes, pe, 0x4550);
    put16(bytes, pe + 4, 0x8664);
    put16(bytes, pe + 6, 1);
    put16(bytes, pe + 20, 240);
    put16(bytes, pe + 22, 0x0022);
    put16(bytes, opt, 0x20b);
    put32(bytes, opt + 32, 0x1000);
    put32(bytes, opt + 36, 0x200);
    put32(bytes, opt + 56, 0x2000);
    put32(bytes, opt + 60, 0x200);
    put32(bytes, directories - 4, 16);
    // IMAGE_DIRECTORY_ENTRY_IMPORT, including the null descriptor.
    put32(bytes, directories + 8, 0x1000);
    put32(bytes, directories + 12, 60);

    put_string(bytes, section, ".idata");
    put32(bytes, section + 8, 0x400);
    put32(bytes, section + 12, 0x1000);
    put32(bytes, section + 16, 0x400);
    put32(bytes, section + 20, 0x200);
    put32(bytes, section + 36, 0xc0000040);

    // Two IMAGE_IMPORT_DESCRIPTOR records followed by a zero record.
    put32(bytes, 0x200, 0x1100);
    put32(bytes, 0x20c, 0x1080);
    put32(bytes, 0x210, 0x1140);
    put32(bytes, 0x214, 0x1120);
    put32(bytes, 0x220, 0x10a0);
    put32(bytes, 0x224, 0x1160);
    put_string(bytes, 0x280, "helper.dll");
    put_string(bytes, 0x2a0, "known-system.dll");

    // File-backed PE32+ lookup and address tables, each terminated by zero.
    for (const std::size_t offset : {std::size_t{0x300}, std::size_t{0x320},
                                     std::size_t{0x340}, std::size_t{0x360}}) {
        put32(bytes, offset, 0x1180);
    }
    put16(bytes, 0x380, 0);
    put_string(bytes, 0x382, "FixtureImport");
    return bytes;
}

Json make_target(const Path& root, const char* destination) {
    return Json{
        {"kind", "app"}, {"directory", u8(root)}, {"output", "app/owned.exe"},
        {"abi", {{"family", "msvc"}, {"target", "x64"}, {"configuration", "dev"}}},
        {"runtimeFiles", Json::array({"one/helper.dll", "two/unused.dll"})},
        {"runtimeDirectories", Json::array({u8(root / "original-search")})},
        {"runtimeStage", {
            {"directory", destination},
            {"selection", {{"source", "pe-artifact"},
                           {"systemDlls", Json::array({"known-system.dll"})}}}
        }}
    };
}

void test_artifact_selection() {
    TempDirectory arena;
    const auto root = std::filesystem::absolute(arena.dir).lexically_normal();
    std::filesystem::create_directories(root / "app");
    std::filesystem::create_directories(root / "one");
    std::filesystem::create_directories(root / "two");
    put(root / "one/helper.dll", "declared helper fixture");
    put(root / "two/unused.dll", "declared unused fixture");
    auto target = make_target(root, "delivered");

    // The request must remain usable before the build produces the artifact.
    assert(!std::filesystem::exists(root / "app/owned.exe"));
    const auto request = runtime_stage_request(target);
    assert(request.at("enabled") == true);
    assert(request.at("selection").at("status") == "deferred");
    assert(request.at("files").empty());
    assert(!std::filesystem::exists(root / "delivered"));

    put(root / "app/owned.exe", make_import_image());
    const auto report = stage_run_runtime(target);
    assert(report.at("ok") == true);
    assert(report.at("copied").size() == 1);
    assert(report.at("request").at("selection").at("source") == "pe-artifact");
    // The configured system import is reported without requiring a local DLL.
    assert(report.at("request").at("selection").dump().find("known-system.dll") != std::string::npos);
    assert(get(root / "delivered/helper.dll") == "declared helper fixture");
    assert(!std::filesystem::exists(root / "delivered/unused.dll"));
    assert(!std::filesystem::exists(root / "delivered/known-system.dll"));
    assert(target.at("runtimeDirectories")[0] == u8(root / "delivered"));
    assert(target.at("runtimeDirectories")[1] == u8(root / "original-search"));
    assert(target.at("stagedRuntimeFiles").size() == 1);
}

void test_missing_artifact_and_metadata() {
    TempDirectory arena;
    const auto root = std::filesystem::absolute(arena.dir).lexically_normal();
    std::filesystem::create_directories(root / "app");
    std::filesystem::create_directories(root / "one");
    std::filesystem::create_directories(root / "two");
    put(root / "one/helper.dll", "declared helper fixture");
    put(root / "two/unused.dll", "declared unused fixture");

    auto missing = make_target(root, "missing-output");
    const auto directories = missing.at("runtimeDirectories");
    assert(runtime_stage_request(missing).at("selection").at("status") == "deferred");
    bool absent = false;
    try { (void)stage_run_runtime(missing); } catch (const internal::Failure&) { absent = true; }
    assert(absent);
    assert(!std::filesystem::exists(root / "missing-output/helper.dll"));
    assert(!std::filesystem::exists(root / "missing-output/unused.dll"));
    assert(missing.at("runtimeDirectories") == directories);

    // A local file without readable PE metadata must fail before copying.
    put(root / "app/owned.exe", "not a PE image");
    auto malformed = make_target(root, "invalid-metadata");
    assert(runtime_stage_request(malformed).at("selection").at("status") == "deferred");
    bool invalid = false;
    try { (void)stage_run_runtime(malformed); } catch (const internal::Failure&) { invalid = true; }
    assert(invalid);
    assert(!std::filesystem::exists(root / "invalid-metadata/helper.dll"));
    assert(!std::filesystem::exists(root / "invalid-metadata/unused.dll"));
    assert(malformed.at("runtimeDirectories") == directories);
}
} // namespace

int main() {
    test_artifact_selection();
    test_missing_artifact_and_metadata();
}
