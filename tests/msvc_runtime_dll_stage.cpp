// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_runtime_dll_stage.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace disk = std::filesystem;
using namespace cx::msvc;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    disk::path root;
    Fixture() {
        const auto base = disk::temp_directory_path();
        for (unsigned i = 0; i < 10000; ++i) {
            auto candidate = base / ("cx-runtime-stage-test-" + std::to_string(i));
            std::error_code ec;
            if (disk::create_directory(candidate, ec)) {
                root = candidate;
                return;
            }
            if (ec && ec != std::errc::file_exists) throw disk::filesystem_error("create fixture", candidate, ec);
        }
        throw std::runtime_error("Cannot allocate fixture directory");
    }
    ~Fixture() {
        std::error_code ec;
        disk::remove_all(root, ec);
    }
};

void write_file(const disk::path& file, const std::string& text) {
    disk::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << text;
    out.close();
    require(static_cast<bool>(out), "fixture write failed");
}

std::string read_file(const disk::path& file) {
    std::ifstream in(file, std::ios::binary);
    require(static_cast<bool>(in), "fixture read failed");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool has_code(const cx::Json& diagnostics, const std::string& code) {
    for (const auto& item : diagnostics)
        if (item.at("code") == code) return true;
    return false;
}
} // namespace

int main() {
    Fixture fixture;
    const auto a = fixture.root / "a" / "runtime.dll";
    const auto b = fixture.root / "b" / "RUNTIME.DLL";
    const auto c = fixture.root / "a" / "other.dll";
    const auto output = fixture.root / "out";
    write_file(a, "runtime fixture");
    write_file(b, "different fixture");
    write_file(c, "other fixture");

    RuntimeDllStageOptions options{output, false};
    auto plan = plan_runtime_dlls({{a, "pkg:a"}, {a, "pkg:shared"}, {c, "pkg:other"}}, options);
    require(plan.ok && plan.entries.size() == 2, "declared plan must deduplicate identical sources");
    require(plan.entries[0].dependencies.size() == 2, "dependency identities must be retained");
    require(!disk::exists(output), "planning must not write");
    auto report = stage_runtime_dlls(plan);
    require(report.at("ok").get<bool>(), "staging failed");
    require(report.at("copied").size() == 2, "copy count mismatch");
    require(read_file(output / "runtime.dll") == "runtime fixture", "runtime content mismatch");
    require(read_file(output / "other.dll") == "other fixture", "other content mismatch");

    auto collision = plan_runtime_dlls({{a, "pkg:a"}, {b, "pkg:b"}}, {fixture.root / "collision", true});
    require(!collision.ok && has_code(collision.diagnostics, "destination-collision"), "case-insensitive collision missing");
    require(!stage_runtime_dlls(collision).at("ok").get<bool>(), "collision must prevent delivery");
    require(!disk::exists(fixture.root / "collision"), "collision must not write");

    write_file(output / "runtime.dll", "existing");
    auto refused = stage_runtime_dlls(plan);
    require(!refused.at("ok").get<bool>() && has_code(refused.at("diagnostics"), "destination-exists"), "existing output must be protected");
    require(read_file(output / "runtime.dll") == "existing", "existing file was changed");
    auto replace = plan_runtime_dlls({{a, "pkg:a"}}, {output, true});
    require(stage_runtime_dlls(replace).at("ok").get<bool>(), "explicit replacement failed");
    require(read_file(output / "runtime.dll") == "runtime fixture", "replacement content mismatch");

    auto alias = plan_runtime_dlls({{a, "pkg:a"}}, {a.parent_path(), true});
    require(!alias.ok && has_code(alias.diagnostics, "source-destination-alias"), "source alias must be rejected");
    auto missing = plan_runtime_dlls({{fixture.root / "missing.dll", "pkg:missing"}}, options);
    require(!missing.ok && has_code(missing.diagnostics, "invalid-source"), "missing source must be diagnosed");
    auto empty_id = plan_runtime_dlls({{a, ""}}, options);
    require(!empty_id.ok && has_code(empty_id.diagnostics, "invalid-declaration"), "identity must be required");

    auto stale = plan_runtime_dlls({{c, "pkg:other"}}, {fixture.root / "stale", false});
    require(stale.ok, "initial plan failed");
    disk::remove(c);
    require(!stage_runtime_dlls(stale).at("ok").get<bool>(), "stale source must be rechecked");
    require(!disk::exists(fixture.root / "stale"), "stale plan must not write");
    return 0;
}
